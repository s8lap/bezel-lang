// Regression tests for issue #9479 — a NULLABLE mixed merge unwrapped with
// `!` and passed as a CALL ARGUMENT never discharged the merge's own
// reference: 64 B per call, the program's OUTPUT correct.
//
// THE DEFECT.
//
// #9257 (v0.359) NORMALIZED the mixed merge to +1: `lowerConditional` RETAINS
// the borrow arm IN ITS OWN BLOCK (the #1948 / #2200 per-arm mint the `string`
// result already uses), so the MERGE carries one reference of its OWN on every
// path — the producer arm's fresh +1, the retained +1 on the borrow path — and
// a CONSUMER discharges it once.
//
// THREE DISCHARGE SITES ASKED A `!`-PEEPING QUESTION — `isPlusOneClosureCondi-
// tionalOperand` (src/codegen/LlvmBackend_Setup.cpp): the DIRECT CALLEE
// (src/codegen/LlvmBackend_Calls2.cpp), the `= null` / `<> null` test and the
// equality comparison (src/codegen/LlvmBackend_Exprs.cpp). The `!` is
// TRANSPARENT (§17.12): `e!` yields `e`'s own pointer (a null-checked borrow
// of the same reference).
//
// THE ARGUMENT POSITION DID NOT. `prepareCallClosureArgRelease`
// (src/codegen/LlvmBackend_Calls2.cpp) asked the PLAIN
// `isPlusOneClosureProducer(argExprs[ai])`, which does not peel a `!` — so a
// `!`-wrapped mixed merge passed as an argument was not recognized as a
// producer and its reference was stranded.
//
// The callee's formal is a PLAIN (non-`scoped`) function-typed parameter, so
// §28.14 (v0.360) makes it CALL-BOUNDED — "the callee receives the callback
// for the duration of the call only" — and the CALL SITE owns the merge's
// reference: it must release it once the call returns (§28.9: the closure
// object is discharged exactly once).
//
// MEASURED on the base (`r30-c1` @ `3575aed65`) with `bezelc --sanitize=address
// --link=system`, the issue's own repro over 200 iterations:
//
//   stdout `7000` (correct)
//   "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)."
//
// (199 on some runs: the LAST iteration's cell is still reachable from the
// live frame at exit, so LeakSanitizer does not count it — the ±1 wobble the
// neighbouring #9257 / #9458 rows also show.)
//
// THE FIX. ONE predicate — "is this expression a closure producer, possibly
// behind a `!`" — now answers the producer question at the argument position,
// and the `!`-peel itself is ONE shared helper (`peelPostfixBang`) that the
// four discharge sites use, so they cannot drift apart in the one thing they
// must agree on: whether the `!` is there at all.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and no double free can hide. `runAot` CANNOT be
// the oracle here: it does not run the AddressSanitizer pass over the
// generated module (only `runAotChecked` sets `opts.sanitizeAddress`), so the
// leak would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9257 / #9458 rows use the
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

// ROW 1 — the issue's LITERAL repro: a NULLABLE mixed merge (`if i < 0 then P
// else g`, one arm a +1 producer, the other a borrow of a nullable local),
// unwrapped with `!` and passed to a nullable PLAIN function-typed formal.
// The callee holds the callback for the duration of the call only (§28.14's
// call-bounded default), so the CALL SITE owns the merge's reference and must
// release it after the call.
//
// The borrow path runs on every iteration (`i < 0` is never true), so the
// merge's value is `g`'s cell and `f!(5) = g(5) = 35`; the total is
// 200 x 35 = 7000.
//
// RED on the base: 12800 B leaked in 200 allocations (199 on some runs). GREEN
// with the fix.
BEZEL_TEST(closure_bang_merge_arg_release_9479,
           issue_repro_bang_wrapped_mixed_merge_passed_as_an_argument) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(f: ((int) -> int)?): int "
        "    if f <> null then return f!(5); end if; "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g: ((int) -> int)? := lambda(x: int) => x * 7; "
        "      t := t + Program.Use((if i < 0 then P else g)!); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "7000\n");
}

// ROW 2 — the same `!`-wrapped merge passed to a FUNCTION VALUE's
// call-bounded formal: the function-value call path asks the same producer
// question at its own argument position (the `producerArg` gate of the
// lowered call's release set), so the same `!` must be peeled there too —
// otherwise one spelling of the same position leaks while the other does not.
//
// The borrow path runs on every iteration, so `fn(5) = g(5) = 35`; the total
// is 200 x 35 = 7000.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(closure_bang_merge_arg_release_9479,
           bang_wrapped_mixed_merge_passed_to_a_function_value) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      var h: ((int) -> int) -> int := "
        "        lambda(fn: (int) -> int): int => fn(5); "
        "      t := t + h((if i < 0 then P else g)!); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "7000\n");
}
