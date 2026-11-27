// Regression tests for issue #9578 — a GENERIC call instantiated at a
// FUNCTION type, used only as an OPERAND of `=` / `<>` (§27.7.1), leaked the
// caller's closure cell: the caller's own +1 on it was never discharged.
//
// THE DEFECT.
//
// §27.7.1 (v0.360) compares two function-typed values with `=` / `<>`, and the
// comparison only READS its operands. §28.9 (v0.360) makes the function value
// itself runtime-managed — "the heap-allocated closure object that backs it" —
// so the cell is the caller's to release, exactly once, at its scope end.
//
// A call to a GENERIC method instantiated at a function type whose result is
// such an operand — `Gen<T>(f: T): T => f;` at `T = (int) -> int` — is a
// PASS-THROUGH: its result IS its argument's own value. The expression-bodied
// generic is lowered inline (`emitInlineGenericMethod`), so the call mints no
// reference of its own and keeps none: the value the caller passed comes back
// unchanged, and the caller's local still owns the ONE reference.
//
// The escape walker had that pass-through recorded for a BIND only (#8743's
// `closureIdentityCallForwardedArg`: `Id<F>(e)` is read as `e`, so `e`
// inherits the position the call occupies, and the forwarded-bind pass then
// decides `e`'s source from what the result does). At every other position the
// identity call's argument was read as an ESCAPE — the conservative default
// for a call argument ("the callee may store the function value") — so at a
// comparison operand the caller's local was classified as escaping, its
// scope-end `bz_closure_release` was never armed, and the cell leaked.
//
// MEASURED on the base (r30-c1 @ 1536c15e3), `bezelc --sanitize=address`
// (LeakSanitizer at exit), the issue's own repro over 200 iterations:
//
//   if Gen(r) = r   ->  "SUMMARY: AddressSanitizer: 64 byte(s) leaked in
//                        1 allocation(s)."
//
// ONE 64 B cell — the method-reference cell `var r: (int) -> int := P;` —
// and the program's OUTPUT was correct throughout (`Gen(r) = r` is TRUE: the
// call hands the caller's own value back, §27.7.1's equality of function
// values).
//
// THE FIX. The escape walker's identity-call path now also applies where the
// call's own position does not CONSUME the value — a reference-equality
// operand, a member-access target, an invocation's callee: the argument
// inherits the result's position, and the result is only READ there, so the
// argument is only read too. The local keeps its +1 and releases it at its
// scope end.
//
// THE CONSUMING POSITIONS ARE STILL EXCLUDED — they keep the base's ESCAPE
// verdict, which is the safe direction (a leak, never an early release). The
// inheritance is taken only where the call's position does not consume the
// value; at a consuming position (a call argument, a store, a return) the
// value may outlive the caller's scope, so the caller must not release it.
// MEASURED: with the inheritance taken at EVERY position, the #8750 shape
// (`new RB(C.Id<Fn>(n ?? g))` — the result stored into a record whose
// component the collection then holds) is a heap-use-after-free: the local
// was released at its scope end while the collection still named the cell.
// The #8743 note records the same hazard for `return Id<F>(n ?? g);`.
//
// NO OVER-RELEASE. The generic call mints nothing, so the comparison has
// nothing to discharge: the local's own scope-end release is the ONE
// discharge. A fix that released the generic call's result would free the
// cell while the local still names it — a heap-use-after-free on the next
// iteration — and a fix that released EVERY operand would trip the runtime's
// §28.9 over-release check ("two releases for one reference"). Both are
// caught by the rows below, which assert the exit code and the exact stdout
// as well as the absence of a leak.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. `runAot` CANNOT
// be the oracle here: it does not set `opts.sanitizeAddress`, so the leak
// would go unreported and every row would be green on the base — pinning
// nothing (lane contract §7). This is the same reason the neighbouring
// #9513 / #9525 / #9526 rows use the checked oracle, and lane-contract §5
// requires it for disposal / ownership work. The rows LOOP (200 iterations
// inside the program), so the leak cannot hide under the sanitizer's noise.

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

// The program under test: `members` is the class's extra members and `mainBody`
// the body of `Main`. Every row loops 200 times, so the leak cannot hide
// under the sanitizer's noise. The class always carries the method reference
// `P` the loop binds `r` to.
std::string program(const std::string& members, const std::string& mainBody) {
    return R"BZL(
module M;
public class Program
  static method P(x: int): int => x + 1;
)BZL" + members + R"BZL(
  public static method Main()
)BZL" + mainBody + R"BZL(
  end Main;
end Program;
)BZL";
}

// The comparison body's loop: 200 iterations of one comparison, counting the
// iterations on which the comparison held.
std::string compareLoop(const std::string& comparison) {
    return "    var t := 0;\n"
           "    var r: (int) -> int := P;\n"
           "    for var i in 0 ..< 200 do\n"
           "      if " + comparison + " then t := t + 1; end if;\n"
           "    end for;\n"
           "    Console.WriteLine(t);\n";
}

// The identity GENERIC method — `Gen<T>(f: T): T => f`, the callee that hands
// its formal straight back. Its result IS the argument's own value (the
// expression-bodied generic is lowered inline and mints no reference), so the
// argument inherits the position the call occupies.
const char* kIdentityGenericMember =
    "  static method Gen<T>(f: T): T => f;\n";

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: the generic call as the LEFT operand of
// `=`. `Gen(r) = r` is TRUE (the call hands the caller's own value back, and
// §27.7.1 compares the two references to `P`), so the total is 200.
//
// RED on the base: 64 B leaked in 1 allocation (the cell `r` names).
// GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_call_operand_closure_release_9578,
           issue_repro_generic_call_left_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kIdentityGenericMember,
                                      compareLoop("Gen(r) = r"))),
                0, "200\n");
}

// ===========================================================================
// ROW 2 — the OTHER operand order: the generic call as the RIGHT operand of
// `=`. The operand is lowered on the right here, so the cell the call hands
// back is a different value from row 1's — and the base leaked it too.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_call_operand_closure_release_9578,
           generic_call_right_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kIdentityGenericMember,
                                      compareLoop("r = Gen(r)"))),
                0, "200\n");
}

// ===========================================================================
// ROW 3 — `<>` instead of `=`: the same comparison, the other operator.
// `Gen(r) <> r` is FALSE (both operands are the reference to `P`), so the
// total is 0.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_call_operand_closure_release_9578,
           generic_call_neq_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kIdentityGenericMember,
                                      compareLoop("Gen(r) <> r"))),
                0, "0\n");
}

// ===========================================================================
// ROW 4 — the EXPLICIT type-argument spelling: `Gen<(int) -> int>(r)`. Under
// §14.5 the written list IS the binding, so the formal is instantiated at
// the function type by the call itself, not by inference — the same position,
// the same verdict.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_call_operand_closure_release_9578,
           generic_call_explicit_type_argument_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kIdentityGenericMember,
                                      compareLoop("Gen<(int) -> int>(r) = r"))),
                0, "200\n");
}

// ===========================================================================
// ROW 5 — the generic INSTANCE method: the same identity body declared as an
// instance member of a class, called on a receiver. The formal is still
// declared at the METHOD's own type parameter and the body is still the
// formal, so the call still hands the argument straight back.
//
// RED on the base: 64 B leaked in 1 allocation. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(generic_call_operand_closure_release_9578,
           generic_instance_method_operand_is_released_spec_27_7_1) {
    const std::string members =
        "  public class Box\n"
        "    method Gen<T>(f: T): T => f;\n"
        "  end Box;\n";
    const std::string body =
        "    var t := 0;\n"
        "    var r: (int) -> int := P;\n"
        "    var b := new Box();\n"
        "    for var i in 0 ..< 200 do\n"
        "      if b.Gen(r) = r then t := t + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n";
    expectClean(runAotChecked(program(members, body)), 0, "200\n");
}

// ===========================================================================
// ROW 6 — the suite's ONE boundary control: a generic call whose body
// returns a FRESH lambda. `Fresh<T>(f: T): (T) -> T => lambda(x: T) => x;`
// mints a cell of its OWN (§27.5 / §28.9), and the comparison is what
// discharges it — the #9513 protocol, unchanged by this fix.
//
// GREEN on the base and with the fix (it is a control, not a pin). It is RED
// under the plausible wrong fix that treats EVERY generic call's result as a
// borrow and leaves the callee's fresh cell to nobody: the fresh cell would
// leak (one 64 B cell per comparison), and under the wrong fix that releases
// the generic call's result as well, the fresh cell would be released twice
// — the runtime's §28.9 over-release check.
//
// `Fresh(r) = r` is FALSE (a fresh lambda never equals a method reference,
// §27.7.1), so the total is 0.
// ===========================================================================
BEZEL_TEST(generic_call_operand_closure_release_9578,
           generic_call_returning_fresh_lambda_is_released_once_spec_28_9) {
    const std::string members =
        "  static method Fresh<T>(f: T): (T) -> T => lambda(x: T) => x;\n";
    expectClean(runAotChecked(program(members,
                                      compareLoop("Fresh(r) = r"))),
                0, "0\n");
}
