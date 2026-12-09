// Regression tests for issue #9592 — a closure local passed to a GENERIC
// bare-`T` formal whose callee BINDS it to a local and RETURNS that local
// leaked the caller's closure cell: the caller's own +1 on the 64 B cell was
// never discharged, once per scope.
//
// THE DEFECT.
//
// §28.14 (v0.360) *The call-bounded default* admits "bound to locals" among
// the uses of a call-bounded callback, so a callee may bind its formal to a
// local of its own; §28.3.5's *Bare-type-parameter returns* row 5 admits a
// return path that "supplies null or a borrow whose sources outlive the call
// — the receiver, a plain source parameter, or static storage", so the RETURN
// of that alias is admitted too. The callee mints no reference of its own —
// the alias local is a BORROW of the formal (§28.3.4: a local bound from a
// borrow is a borrow; §28.1: a function-typed parameter is always an
// unmodified borrow whose single reference belongs to the caller) — so the
// value that comes back is the CALLER's own value, and the caller's +1 is the
// caller's to discharge at its scope end (§28.9: every function-value holder
// releases exactly one reference).
//
// MEASURED on the base (r30-c1 @ 8af7f548b), the issue's own repro over 200
// iterations, `bezelc --sanitize=address` (LeakSanitizer at exit):
//
//   "SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1 allocation(s)."
//
// ONE 64 B cell — the method-reference cell `var r: (int) -> int := P;` — and
// the program's OUTPUT was correct throughout (`GenA(r) = r` is TRUE: the call
// hands the caller's own value back, §27.7.1's equality of function values).
//
// FROM THE IR (objdump of the ASan binary). `main` calls the specialization
// `Program$GenA$spec`, whose whole body is `mov %rdi,%rax ; ret` — the
// argument's own pointer, no retain and no release — and `main` carried ZERO
// `bz_closure_release` call sites: the caller's own +1 was stranded. The
// identity shape of #9578 (`=> f`), at the same operand, has TWO such sites
// and is clean.
//
// THE FIX. The escape walker's "the call hands its argument straight back"
// predicate (`closureIdentityCallForwardedArg`, #8743 / #9578) now also
// recognises the ALIAS-RETURN body — a BLOCK-bodied callee whose body binds
// the formal to a local and returns that local. The argument then inherits
// the position the call occupies, exactly as the identity call's argument
// does, and the local keeps its own reference and discharges it at its scope
// end.
//
// THE CONSUMING POSITIONS KEEP THE BASE'S ESCAPE VERDICT — the safe
// direction (a leak, never an early release). The inheritance is taken only
// where the call's own position does not consume the value; at a consuming
// position (a store, a call argument, a return) the value may outlive the
// caller's scope, so the caller must not release it.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. `runAot` CANNOT
// be the oracle here: it does not set `opts.sanitizeAddress`, so the leak
// would go unreported and every row would be green on the base — pinning
// nothing (lane contract §7). The rows LOOP (200 iterations inside the
// program), so the leak cannot hide under the sanitizer's noise.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
            bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The issue's LITERAL repro: the callee BINDS the formal to a local and
// RETURNS that local, and the call's result is the LEFT operand of `=`
// (§27.7.1, which only READS its operands). `GenA(r) = r` is TRUE, so the
// total is 200.
//
// RED on the base: 64 B leaked in 1 allocation (the cell `r` names).
// GREEN with the fix.
const char* kIssueRepro = R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
  static method GenA<T>(f: T): T
    var x := f;
    return x;
  end GenA;
  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      if GenA(r) = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

// The same call with its result BOUND to a local of the caller's own. The
// bound local holds no reference of its own (a borrow-initialized closure
// local is neither retained nor released), so the caller's local still holds
// the ONE reference — and it must discharge it at its scope end (§28.9).
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
const char* kResultBound = R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
  static method GenA<T>(f: T): T
    var x := f;
    return x;
  end GenA;
  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      var q := GenA(r);
      if q = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

// THE SUITE'S BOUNDARY CONTROL: the callee STORES the formal into a field
// declared at its own type parameter (`new Box<T>(f)`) and returns it. The
// callee then keeps a reference of its own, so the CALLER must not discharge
// the cell early — an over-release is worse than the leak.
//
// The cell is still alive at exit, so this program LEAKS; that is the
// UNCHANGED verdict (the safe direction, §28.9), and the row pins it: the
// report must be a LEAK-ONLY one (no AddressSanitizer memory error and no
// §28.9 over-release abort) and the leak must still be there.
//
// GREEN on the base and with the fix. It is RED under the plausible wrong
// fix that treats EVERY bare-`T` formal as a pass-through (the commit body
// names it): the caller's local would then discharge the cell the callee's
// field still names, and the report would stop being a leak-only one.
const char* kStoringCallee = R"BZL(
module M;
public class Box<T>
  public V: T?;
  public constructor(v: T) end constructor;
end Box;
public class Program
  static method P(x: int): int => x + 1;
  static method GenS<T>(f: T): T
    var b := new Box<T>(f);
    var x := f;
    return x;
  end GenS;
  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      if GenS(r) = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: the alias-returning generic call as the
// LEFT operand of `=`.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_type_param_alias_return_closure_release_9592,
           issue_repro_generic_alias_return_is_released_spec_28_9) {
    expectClean(runAotChecked(kIssueRepro), 0, "200\n");
}

// ===========================================================================
// ROW 2 — the same call with its result bound to a local of the caller's own.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_type_param_alias_return_closure_release_9592,
           generic_alias_return_result_bound_to_a_local_is_released_spec_28_9) {
    expectClean(runAotChecked(kResultBound), 0, "200\n");
}

// ===========================================================================
// ROW 3 — the suite's ONE boundary control: a callee that STORES the formal
// keeps a reference of its own, so the caller must not discharge the cell
// early. The leak is the UNCHANGED verdict; what the row pins is that the
// report stays a LEAK-ONLY one — no AddressSanitizer memory error, no §28.9
// over-release abort.
//
// GREEN on the base and with the fix; RED under the wrong fix the commit body
// names.
// ===========================================================================
BEZEL_TEST(generic_type_param_alias_return_closure_release_9592,
           generic_storing_callee_keeps_the_cell_spec_28_14) {
    const JitResult r = runAotChecked(kStoringCallee);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    // The program's own output is correct — the callee hands the caller's own
    // value back, so the comparison holds on every iteration.
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    // No MEMORY ERROR: the cell was not freed while the callee's field still
    // named it, and the runtime's over-release check did not fire.
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
    // #9543 lane G (§28.9, v0.361): the field's store takes its own
    // reference and the caller's local gives its own back at scope end, so
    // the one cell this row used to leak is released.
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
            text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected none)\n";
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
}

// ===========================================================================
// fix-forward #9592 — the SOURCE is REASSIGNED while the bound result is
// still live (`var c := GenA(b); b := Q; c(1);`).
//
// The bound local `c` holds the call's result — `b`'s own cell — with NO
// reference of its own (the #8743 forwarded bind). `b := Q` releases the
// cell `b` held (§28.9: the overwrite gives the displaced reference back),
// so if `b` is ALSO armed for its scope-end release through the forward,
// `c(1)` calls freed memory. The fix-forward declines the forward for a
// source the body reassigns: the bind is an ESCAPE of `b` again, the cell
// is kept (a leak at worst, never an early release — §28.9), and every call
// through `c` sees a live cell.
//
// The ORACLE is the memory-error half only: no AddressSanitizer report, no
// use-after-free, no §28.9 over-release abort, and the program's exact
// output (200 × (P(1) + Q(1)) = 200 × (2 + 3) = 1000). The kept cell's leak
// is the base's verdict and is NOT asserted either way.
// ===========================================================================
namespace {

// LeakSanitizer's byte count (0 when it printed no summary); prints it.
unsigned long long leakedBytes(const std::string& text) {
    unsigned long long bytes = 0, allocs = 0;
    if (!bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs))
        return 0ull;
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    return bytes;
}

void expectNoMemoryError(const JitResult& r, const std::string& out,
                       unsigned long long maxLeakBytes) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    BEZEL_EXPECT_TRUE(leakedBytes(text) <= maxLeakBytes);
}

// The ALIAS-RETURN callee (#9592's own arm). RED on 667d8b81d (the two
// commits without this fix-forward): heap-use-after-free at `c(1)`. On the
// base before #9592 the alias body was not a forward, so it only leaked.
const char* kReassignedSourceAlias = R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
  static method Q(x: int): int => x + 2;
  static method GenA<T>(f: T): T
    var x := f;
    return x;
  end GenA;
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var b: (int) -> int := P;
      var c := GenA(b);
      b := Q;
      t := t + c(1) + b(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

// The IDENTITY callee (`=> f`, #8743 / #9578, already on staging). The same
// guard covers it: RED on staging AND on 667d8b81d (heap-use-after-free at
// `c(1)`), GREEN with the fix-forward.
const char* kReassignedSourceIdentity = R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
  static method Q(x: int): int => x + 2;
  static method GenA<T>(f: T): T => f;
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var b: (int) -> int := P;
      var c := GenA(b);
      b := Q;
      t := t + c(1) + b(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

}  // namespace

// ROW 4 — the alias-return callee, source reassigned while the result lives.
// RED on 667d8b81d (heap-use-after-free); GREEN with the fix-forward.
BEZEL_TEST(generic_type_param_alias_return_closure_release_9592,
           reassigned_source_of_an_alias_return_result_is_not_released_early_spec_28_9) {
    expectNoMemoryError(runAotChecked(kReassignedSourceAlias), "1000\n", 12800ull);
}

// ROW 5 — the identity callee, the same shape. RED on staging and on
// 667d8b81d (heap-use-after-free); GREEN with the fix-forward.
BEZEL_TEST(generic_type_param_alias_return_closure_release_9592,
           reassigned_source_of_an_identity_result_is_not_released_early_spec_28_9) {
    expectNoMemoryError(runAotChecked(kReassignedSourceIdentity), "1000\n", 12800ull);
}
