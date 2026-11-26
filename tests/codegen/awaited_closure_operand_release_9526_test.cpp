// Regression tests for issue #9526 — an AWAITED closure return used only as an
// OPERAND of `=` / `<>` (§27.7.1) minted its 64 B closure cell and nothing
// ever released it: one cell leaked per comparison.
//
// THE DEFECT.
//
// An `await` of a `Task<fn>` hands the AWAITER an owned temporary: the task's
// completion mints the +1 on the closure cell and transfers it to the awaiter
// (§28.9, v0.360), verbatim:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the awaiter owns that single reference from there on. §28.3.11 (v0.360)
// then puts the unbound temporary's disposal at the end of the full
// expression:
//
//   "Such a temporary is disposed at the **end of the full expression** in
//    which it is produced, after every use of it within that expression has
//    completed"
//
// The §27.7.1 comparison only READS its operands, so the awaited cell is at
// its LAST USE there — the comparison expression is what discharges it.
//
// But the comparison arm (`lowerBinary`'s §27.7.1 `bz_closure_value_equals`
// arm) discharged only the `isProducerClosureOperand` set, and that set was
// missing the AWAITED producer class. `isAwaitedClosureReturnCall` (#3927) —
// the recognizer every OTHER discharge site already asks
// (`collectClosureReleaseEligible`'s producer walk, LlvmBackend_Setup.cpp
// ~L40562; the closure-local reassignment path, ~L41622; the closure slot's
// producer set, LlvmBackend_ElementPolicy.cpp ~L623) — was consulted by
// NEITHER comparison site.
//
// MEASURED on the base (r30-c1 @ 4adb29790), `bezelc --sanitize=address`
// (LeakSanitizer at exit), over 200 iterations:
//
//   `(await C.MkA()) = g`  (the await on the LEFT)  -> "SUMMARY:
//     AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)."  (200 x
//     64 B; the allocation is in the awaited method's resume,
//     `bz$async$M.C$MkA$Resume`)
//   `g = (await C.MkA())`  (the await on the RIGHT) -> 12800 B / 200
//   `(await C.MkA()) <> g`                            -> 12800 B / 200
//   `(await C.MkA()) = (await C.MkB())`  (BOTH awaited) -> 25600 B / 400
//   `(await C.MkA()) = null`  (the null-test arm)       -> 12800 B / 200
//
// The program's own OUTPUT was correct throughout (the cell works; only its
// lifetime was wrong): `(await C.MkA()) = g` is FALSE (§27.7.1: a lambda
// equals only itself, so the awaited closure and `g` are unequal) and
// `(await C.MkA()) <> g` is TRUE.
//
// THE FIX. The comparison's operand set is the PRODUCER set — the question
// every other discharge site asks — and the AWAITED closure joins it. Both
// comparison sites (the §27.7.1 function-value arm and the null-test arm)
// ask the SAME question, through ONE shared lambda, so the two halves of the
// protocol cannot drift apart.
//
// NO OVER-RELEASE. The gate is the OPERAND EXPRESSION'S SHAPE: only an
// `await` whose awaited type is a function type can match, so a NAMED LOCAL,
// a field, a parameter or an alias — which owns its own reference and
// discharges it at its scope end — can NEVER match, and the comparison cannot
// double-free it. The `f = f` boundary row asserts that. An `await` BOUND to
// a local (`var f := await C.MkA();`) is that local's INITIALIZER, not an
// operand expression, so the comparison never sees it; the local's scope-end
// release discharges that cell, exactly as it always did.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. `runAot` CANNOT
// be the oracle here: it does not set `opts.sanitizeAddress`, so the leak
// would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9513 rows
// (tests/codegen/closure_returning_call_operand_release_9513_test.cpp) use the
// checked oracle, and lane-contract §5 requires it for disposal/ownership /
// async work. The rows LOOP (200 iterations inside the program), so the leak
// cannot hide under the sanitizer's noise.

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

// The program under test: `members` is the class's extra members and
// `runBody` the body of `Run`. Every row loops 200 times, so the leak cannot
// hide under the sanitizer's noise.
std::string program(const std::string& members, const std::string& runBody) {
    return R"BZL(
module M;
import System;
import System.Threading.Tasks;
public class C
)BZL" + members + R"BZL(
  public static async method Run(): Task<int>
)BZL" + runBody + R"BZL(
  end Run;
  public static async method Main(): Task<int>
    var total := await C.Run();
    Console.WriteLine("total=" + total.ToString());
    return 0;
  end Main;
end C;
)BZL";
}

// The awaited closure-returning method — §27.5's "a method may return a
// function value", delivered through a `Task`. The task's completion mints the
// +1 on the cell and transfers it to the AWAITER (§28.9), so the awaiter owns
// that single reference.
const char* kAwaitedClosureReturningMember =
    "  public static async method MkA(): Task<() -> int>\n"
    "    return lambda() => 7;\n"
    "  end MkA;\n";

// The SECOND awaited closure-returning method, for the both-operands row.
const char* kAwaitedClosureReturningMemberB =
    "  public static async method MkB(): Task<() -> int>\n"
    "    return lambda() => 9;\n"
    "  end MkB;\n";

// The comparison body's loop: 200 iterations of one comparison, counting the
// iterations on which the comparison held.
std::string compareLoop(const std::string& comparison) {
    return "    var t := 0;\n"
           "    var g := lambda() => 7;\n"
           "    var i := 0;\n"
           "    while i < 200 do\n"
           "      if " + comparison + " then t := t + 1; end if;\n"
           "      i := i + 1;\n"
           "    end while;\n"
           "    return t;\n";
}

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro: the AWAITED closure as the LEFT operand
// of `=`. `(await C.MkA()) = g` is FALSE (§27.7.1: "A lambda (closure) value
// equals only itself — reference equality on the closure instance", and the
// awaited closure is a different object from `g`), so the total is 0.
//
// RED on the base: 12800 B leaked in 200 allocations (one 64 B cell per
// comparison, allocated in the awaited method's resume). GREEN with the fix.
// ===========================================================================
BEZEL_TEST(awaited_closure_operand_release_9526,
           issue_repro_awaited_closure_left_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kAwaitedClosureReturningMember,
                                      compareLoop("(await C.MkA()) = g"))),
                0, "total=0\n");
}

// ===========================================================================
// ROW 2 — the OTHER operand order: the awaited closure as the RIGHT operand
// of `=`. The operand is lowered on the right here, so the cell the task
// completion hands over is a different value from row 1's — and the base
// leaked it too (12800 B / 200).
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(awaited_closure_operand_release_9526,
           awaited_closure_right_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kAwaitedClosureReturningMember,
                                      compareLoop("g = (await C.MkA())"))),
                0, "total=0\n");
}

// ===========================================================================
// ROW 3 — `<>` instead of `=`: the same comparison, the other operator.
// `(await C.MkA()) <> g` is TRUE, so the total is 200.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(awaited_closure_operand_release_9526,
           awaited_closure_neq_operand_is_released_spec_27_7_1) {
    expectClean(runAotChecked(program(kAwaitedClosureReturningMember,
                                      compareLoop("(await C.MkA()) <> g"))),
                0, "total=200\n");
}

// ===========================================================================
// ROW 4 — BOTH operands are awaited closures: each await mints its OWN fresh
// cell and each must be discharged once — so the base leaked TWO cells per
// comparison.
//
// `(await C.MkA()) = (await C.MkB())` is FALSE (two distinct closure
// objects), so the total is 0.
//
// RED on the base: 25600 B leaked in 400 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(awaited_closure_operand_release_9526,
           awaited_closure_both_operands_are_released_spec_27_7_1) {
    const std::string members =
        std::string(kAwaitedClosureReturningMember) + kAwaitedClosureReturningMemberB;
    expectClean(runAotChecked(
                    program(members, compareLoop("(await C.MkA()) = (await C.MkB())"))),
                0, "total=0\n");
}

// ===========================================================================
// ROW 5 — the NULL-TEST arm: `(await C.MkA()) = null` reads only the
// operand's null-ness, so the null test is the awaited cell's last use there
// too — the SAME shared predicate answers for both comparison sites.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(awaited_closure_operand_release_9526,
           awaited_closure_vs_null_is_released_spec_28_9) {
    expectClean(runAotChecked(program(kAwaitedClosureReturningMember,
                                      compareLoop("(await C.MkA()) = null"))),
                0, "total=0\n");
}

// ===========================================================================
// ROW 6 — the awaited closure is ALSO BOUND ELSEWHERE: the local `f` holds
// the cell one `await` handed over, and the comparison's operand is a FRESH
// await. The comparison must discharge the FRESH await's cell only; the
// LOCAL's cell stays the local's to release at its scope end (§28.9).
// `(await C.MkA()) = f` is FALSE (two distinct closure objects), so the total
// is 0.
//
// RED on the base: 12800 B leaked in 200 allocations (the fresh await's cell).
// GREEN with the fix — and GREEN under a wrong fix that released the local's
// cell too, which the runtime's §28.9 over-release check reports.
//
// ===========================================================================
BEZEL_TEST(awaited_closure_operand_release_9526,
           awaited_closure_with_cell_also_bound_is_released_spec_28_9) {
    const std::string body =
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var f := await C.MkA();\n"
        "      if (await C.MkA()) = f then t := t + 1; end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return t;\n";
    expectClean(runAotChecked(program(kAwaitedClosureReturningMember, body)),
                0, "total=0\n");
}

// ===========================================================================
// ROW 7 — the BOUNDARY CONTROL: a NAMED LOCAL operand is NOT released by
// the comparison. `f = f` compares the same closure instance with itself, so
// it is TRUE (§27.7.1) and the total is 200.
//
// The local owns its cell, and the local's scope-end release discharges it —
// so the comparison must NOT release it as well. This row is RED under a
// plausible wrong fix (one that releases EVERY function-typed operand, not
// only the producer ones): the cell's reference count would reach 0 at the
// comparison and go NEGATIVE at the scope end, which the runtime's §28.9
// over-release check reports.
//
// GREEN on the base and with the fix (it pins the boundary, not the bug).
// ===========================================================================
BEZEL_TEST(awaited_closure_operand_release_9526,
           local_operand_is_not_released_spec_28_9) {
    const std::string body =
        "    var t := 0;\n"
        "    var i := 0;\n"
        "    while i < 200 do\n"
        "      var f := await C.MkA();\n"
        "      if f = f then t := t + 1; end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return t;\n";
    expectClean(runAotChecked(program(kAwaitedClosureReturningMember, body)),
                0, "total=200\n");
}
