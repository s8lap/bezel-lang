// Regression tests for issue #9593 — a closure local passed to a GENERIC
// bare-`T` formal whose callee RETURNS it into a NULLABLE `T?` slot leaked
// the caller's closure cell: the caller's own +1 on the 64 B cell was never
// discharged, once per scope.
//
// THE DEFECT.
//
// The callee hands its argument back — its whole body is the formal — so the
// value that comes back is the CALLER's own value, and the caller's +1 is the
// caller's to discharge at its scope end (§28.9: every function-value holder
// releases exactly one reference). §28.3.5's *Bare-type-parameter returns*
// row 5 admits the return path: "every return path supplies null or a borrow
// whose sources outlive the call — the receiver, a plain source parameter, or
// static storage", and the formal IS a plain source parameter.
//
// MEASURED on the base (r30-c1 @ 8af7f548b), the issue's own repro over 200
// iterations, `bezelc --sanitize=address` (LeakSanitizer at exit):
//
//   "SUMMARY: AddressSanitizer: 64 byte(s) leaked in 1 allocation(s)."
//
// ONE 64 B cell — the method-reference cell `var r: (int) -> int := P;` — and
// the program's OUTPUT was correct throughout (`GenN(r) = r` is TRUE: the call
// hands the caller's own value back, §27.7.1's equality of function values).
//
// FROM THE IR (objdump of the ASan binary). `main` never calls
// `bz$M.Program$GenN`: the expression-bodied generic is lowered inline, so
// the call mints no reference of its own and keeps none, and the result IS
// the argument's own value. `main` carried ZERO `bz_closure_release` call
// sites — the caller's own +1 was stranded.
//
// THE FIX. The escape walker's "the call hands its argument straight back"
// predicate (`closureIdentityCallForwardedArg`, #8743 / #9578) now also
// accepts the NULLABLE form of the callee's return slot: a return slot
// declared `T?` — the NULLABLE form of the formal's own type parameter —
// is the same pass-through as the bare `T` slot, because the PROOF is the
// CALLEE'S BODY: a callee whose body is the formal keeps nothing of it past
// the call, whatever its return slot is declared to be.
//
// THE READING, RECORDED (lane contract §13). §28.3's *Set-erasing
// positions* reads "a … return slot … whose declared, pre-substitution type …
// is a bare type parameter, at an instantiation substituting a function type
// or `Object`, nullable or not, for it". Whether the "nullable or not" clause
// qualifies the SUBSTITUTION (the position's declared type is then `T?`,
// which is not a "bare type parameter" in the spec's own vocabulary —
// §28.3.8's depth-one bound names "a type parameter, bare, nullable or
// within a type argument") or the POSITION's declared type is not settled by
// this fix and is left to the next spec pass; THIS FIX DOES NOT DEPEND ON
// IT. Two readings that support the NULLABLE form are recorded for that
// pass: §28.3.5's announcement-table *Keying* strips nullability and names
// `T?` explicitly ("`Task?`, `IEnumerable<T>?`, `T?` qualify as their
// unstripped kinds"), and the compiler's own set-erasing classification
// (`MethodOwnership::queueSetErasingPosition`, src/ownership/
// Ownership_Checks.cpp) tests the RESOLVED type's kind and declaration, not
// its nullability.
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

// The issue's LITERAL repro: the callee RETURNS the formal into a NULLABLE
// `T?` slot, and the call's result is the LEFT operand of `=` (§27.7.1,
// which only READS its operands). `GenN(r) = r` is TRUE, so the total is 200.
//
// RED on the base: 64 B leaked in 1 allocation (the cell `r` names).
// GREEN with the fix.
const char* kIssueRepro = R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
  static method GenN<T>(f: T): T? => f;
  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      if GenN(r) = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

// The EXPLICIT type-argument spelling: `GenN<(int) -> int>(r)`. Under §14.5
// the written list IS the binding, so the formal is instantiated at the
// function type by the call itself, not by inference — the same position, the
// same verdict.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
const char* kExplicitTypeArgument = R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
  static method GenN<T>(f: T): T? => f;
  public static method Main()
    var t := 0;
    var r: (int) -> int := P;
    for var i in 0 ..< 200 do
      if GenN<(int) -> int>(r) = r then t := t + 1; end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

// THE SUITE'S BOUNDARY CONTROL: the callee STORES the formal into a field
// declared at its own type parameter (`new Box<T>(f)`) and returns it into
// the same NULLABLE slot. The callee then keeps a reference of its own, so
// the CALLER must not discharge the cell early — an over-release is worse
// than the leak.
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
  static method GenS<T>(f: T): T?
    var b := new Box<T>(f);
    return f;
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
// ROW 1 — the issue's LITERAL repro: the nullable-slot generic call as the
// LEFT operand of `=`.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_type_param_nullable_return_closure_release_9593,
           issue_repro_generic_nullable_return_is_released_spec_28_9) {
    expectClean(runAotChecked(kIssueRepro), 0, "200\n");
}

// ===========================================================================
// ROW 2 — the EXPLICIT type-argument spelling: under §14.5 the written list
// IS the binding, so the formal is instantiated at the function type by the
// call itself.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_type_param_nullable_return_closure_release_9593,
           generic_nullable_return_explicit_type_argument_is_released_spec_14_5) {
    expectClean(runAotChecked(kExplicitTypeArgument), 0, "200\n");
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
BEZEL_TEST(generic_type_param_nullable_return_closure_release_9593,
           generic_nullable_return_storing_callee_keeps_the_cell_spec_28_14) {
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
// fix-forward #9592 — the SOURCE is REASSIGNED while the bound `T?` result
// is still live (`var c := GenA(b); b := Q; if c <> null then c(1) …`).
//
// The bound local `c` holds `b`'s own cell with no reference of its own;
// `b := Q` releases that cell (§28.9), so a forward that ALSO arms `b`'s
// scope-end release leaves `c` naming freed memory. The fix-forward declines
// the forward for a source the body reassigns: the cell is kept (a leak at
// worst, never an early release — §28.9).
//
// The ORACLE is the memory-error half only (no AddressSanitizer report, no
// use-after-free, no §28.9 over-release abort, the exact output 200 × (2 +
// 3) = 1000); the kept cell's leak is NOT asserted either way.
//
// RED on 667d8b81d (heap-use-after-free at `c(1)`); GREEN with the
// fix-forward.
// ===========================================================================
namespace {

const char* kReassignedSourceNullable = R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
  static method Q(x: int): int => x + 2;
  static method GenA<T>(f: T): T? => f;
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var b: (int) -> int := P;
      var c := GenA(b);
      b := Q;
      if c <> null then t := t + c(1) + b(1); end if;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
)BZL";

}  // namespace

BEZEL_TEST(generic_type_param_nullable_return_closure_release_9593,
           reassigned_source_of_a_nullable_return_result_is_not_released_early_spec_28_9) {
    const JitResult r = runAotChecked(kReassignedSourceNullable);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_EQ(r.stdoutText, "1000\n");
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
    // The measured leak is the row's CEILING (#9952): a leak that grows fails.
    unsigned long long bytes = 0, allocs = 0;
    bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    std::cout << "    [ LEAK COUNT ] " << allocs << " allocation(s) / "
              << bytes << " byte(s) leaked\n";
    BEZEL_EXPECT_TRUE(bytes <= 12800ull);
}
