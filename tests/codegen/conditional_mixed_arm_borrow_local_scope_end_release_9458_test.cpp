// Regression tests for issue #9458 — an OWNING function-typed local that is the
// BORROW arm of a MIXED conditional (`if c then P else g`) was never released
// at its own scope end: 64 B per scope, the program's OUTPUT correct.
//
// THE DEFECT.
//
// §27.6 (v0.360) forms a method reference as a FUNCTION VALUE and §28.9
// (v0.360) puts a function value's backing object under the runtime's
// lifetime, verbatim:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the 64 B cell a lambda literal forms is a +1 the OWNER must discharge
// exactly once. The owner of `var g := lambda(x: int) => x * 7;` is `g`.
//
// #9257 (v0.359) NORMALIZED the mixed merge: `lowerConditional` RETAINS the
// borrow arm IN ITS OWN BLOCK (the #1948 / #2200 per-arm mint the `string`
// result already uses), so the MERGE carries one reference of its OWN on every
// path and the consumer discharges it once. The retain mints the MERGE's
// reference and leaves the SOURCE's own reference untouched — so the SOURCE
// still owns its cell and must still RELEASE it at its own scope end.
//
// BUT THE ESCAPE WALK SAID OTHERWISE. `ClosureEscapeWalker`
// (src/codegen/LlvmBackend_Setup.cpp) walks a LocalDecl's initializer with
// `safeRead=false` (the bind may hand the value on) and the ConditionalExpr
// arm inherited that into each branch, so the borrow arm's read of `g` read
// as a plain ESCAPE of `g`. An escaping local gets NO scope-end release, so
// `g`'s own cell was never given back: it leaked, once per scope, on the
// borrow path.
//
// MEASURED on the base (`r30-c1` @ `da324274b`) with `bezelc --sanitize=address
// --link=system`, the issue's own repro over 200 iterations:
//
//   stdout `7000` (correct)
//   "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)."
//
// (199 on some runs: the LAST iteration's cell is still reachable from the
// live frame at exit, so LeakSanitizer does not count it — the ±1 wobble the
// neighbouring #9257 rows also show.)
//
// THE FIX. The walker's ConditionalExpr arm asks the Emitter's OWN
// `isMixedArmClosureConditional` — the SAME predicate `lowerConditional` asks
// before it retains the borrow arm, and the same predicate
// `isPlusOneClosureProducer` asks before it calls the merge a producer —
// whether the arm it is walking is that mixed conditional's BORROW arm, and
// reads it as a SAFE read when it is. The relief and the mint are driven by
// ONE question, so they cannot drift apart: a relief the mint does not honour
// would release a reference the merge still owns.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and no double free can hide. `runAot` CANNOT be
// the oracle here: it does not run the AddressSanitizer pass over the
// generated module (only `runAotChecked` sets `opts.sanitizeAddress`), so the
// leak would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9257 rows
// (tests/codegen/conditional_mixed_arm_closure_release_9257_test.cpp) use the
// checked oracle, and lane-contract §5 requires it for disposal/ownership
// work. The rows LOOP (200 iterations inside the program), so the leak cannot
// hide under the sanitizer's noise.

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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// ROW 1 — the issue's LITERAL repro: a function-typed local `g` (an OWNING
// producer of its own 64 B cell) is the BORROW arm of a mixed conditional,
// whose other arm is a method reference (`P`, a +1 producer). Only the borrow
// path ever runs (`i < 0` is never true), so the leaked cell is `g`'s own.
// `g(5) = 35`, so the total is 200 x 35 = 7000.
//
// RED on the base: 12800 B leaked in 200 allocations (199 on some runs — the
// last iteration's cell is still reachable at exit). GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_borrow_local_scope_end_release_9458,
           issue_repro_borrow_arm_of_mixed_conditional_is_released) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      var f := (if i < 0 then P else g); t := t + f(5); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "7000\n");
}

// ROW 2 — the PRODUCER arm actually taken (`i >= 0`), so the merge is the
// method reference's own fresh cell and the borrow arm never runs. The leak
// was the SOURCE's cell either way: `g` owns it and must release it at its
// own scope end whichever arm ran. `P(5) = 5`, so the total is 200 x 5 =
// 1000.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_borrow_local_scope_end_release_9458,
           producer_arm_taken_still_releases_the_borrow_local) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      var f := (if i >= 0 then P else g); t := t + f(5); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "1000\n");
}

// ROW 3 — a LAMBDA-LITERAL producer arm: the other +1 producer shape §27.6
// admits (a method reference is the other). The merge is the lambda's own
// fresh cell on the producer path and `g`'s retained cell on the borrow path,
// and `g` must release its own cell either way. `g(5) = 35`, so the total is
// 200 x 35 = 7000.
//
// RED on the base: 12736 B leaked in 199 allocations. GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_borrow_local_scope_end_release_9458,
           lambda_literal_producer_arm_releases_the_borrow_local) {
    const std::string src =
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      var f := (if i < 0 then lambda(x: int) => x else g); "
        "      t := t + f(5); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "7000\n");
}

// ROW 4 — the mixed conditional passed STRAIGHT to a parameter: the merge's
// reference is discharged by the CALL SITE (§28.14: a function-typed formal
// without `scoped` is call-bounded — "the callee receives the callback for
// the duration of the call only"), not by a local's scope-end release, so
// this shape exercises the other discharge path. `g`'s own cell is still
// `g`'s to release. `g(5) = 35`, so the total is 200 x 35 = 7000.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_borrow_local_scope_end_release_9458,
           mixed_conditional_passed_as_an_argument_releases_the_borrow_local) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(f: (int) -> int): int => f(5); "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use((if i < 0 then P else g)); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "7000\n");
}
