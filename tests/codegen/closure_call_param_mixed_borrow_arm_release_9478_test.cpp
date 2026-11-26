// Regression tests for issue #9478 — a CALLER-OWNED closure local passed BY
// VALUE to a user method whose plain (non-`scoped`) function-typed PARAMETER is
// the BORROW arm of a MIXED conditional was never released at its own scope
// end: 64 B per call, the program's OUTPUT correct.
//
// THE DEFECT.
//
// §28.14 (v0.360) makes a function-typed parameter declared WITHOUT `scoped`
// CALL-BOUNDED:
//
//   "A function-typed parameter declared *without* `scoped` is **call-bounded**:
//    the callee receives the callback for the duration of the call only"
//
// so a callee that only READS its formal, or ASSIGNS to it, or uses it as a
// MIXED conditional's borrow arm holds no reference to the caller's closure
// after the call returns — the caller's own +1 is the caller's to release at
// ITS scope end (§28.9: the closure object is discharged exactly once, by the
// holder of the reference).
//
// The MIXED-CONDITIONAL case is the one the callee-body walk could not prove.
// #9257 (v0.359) NORMALIZED the mixed merge to +1: `lowerConditional` RETAINS
// the borrow arm IN ITS OWN BLOCK, so the MERGE carries one reference of its
// OWN on every path — the producer arm's fresh +1, the retained +1 on the
// borrow path — and the CONSUMER discharges it once. The consumer here is
// inside the callee: the callee's own local, whose scope-end release drops the
// merge's reference BEFORE the call returns (the direct-invocation spelling
// discharges it at the direct call instead). The per-arm retain mints the
// MERGE's reference and leaves the SOURCE's (the caller's) reference
// untouched — so the caller's local must still release its own cell.
//
// BUT THE CALLEE-BODY WALK FAILED CLOSED. `FormalInvocationOnlyWalk`
// (src/codegen/LlvmBackend_Calls2.cpp) walks a conditional's arms like any
// other expression, so a bare read of the formal in an arm hit the
// IdentifierExpr arm (`if (id->name == name) ok = false;`) and the walk
// failed. The escape walk (`ClosureEscapeWalker`, src/codegen/LlvmBackend_Setup.cpp)
// then had no proof that the callee keeps nothing of the callback, so it
// classified the CALLER's argument read as an ESCAPE — and an escaping local
// gets NO scope-end release. The caller's own +1 was stranded: 64 B per call.
//
// MEASURED on the base (`r30-c1` @ `3575aed65`) with `bezelc --sanitize=address
// --link=system`, the issue's own repro over 200 iterations:
//
//   stdout `1000` (correct)
//   "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)."
//
// (199 on some runs: the LAST iteration's cell is still reachable from the
// live frame at exit, so LeakSanitizer does not count it — the ±1 wobble the
// neighbouring #9257 / #9458 rows also show.)
//
// THE FIX. The callee-body walk now admits a use of the formal as the BORROW
// arm of a MIXED closure conditional, and it asks the EMITTER's own
// `isMixedArmClosureConditional` — the SAME predicate `lowerConditional` asks
// before it retains the borrow arm, and the same predicate
// `isPlusOneClosureProducer` asks before it calls the merge a producer — so
// the walker's relief and the lowering's per-arm mint are driven by ONE
// question and cannot drift apart: a relief the mint does not honour would
// release a reference the merge still owns.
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

// ROW 1 — the issue's LITERAL repro. The callee's formal `g` is the BORROW
// arm of a mixed conditional whose other arm is a method reference (`P`, a +1
// producer); the callee binds the merge to its own local `f` and invokes it.
// The merge's reference is the callee's local's to discharge (at the callee's
// scope end, inside the callee), so the CALLER's `g` keeps its own reference
// and must release it at the CALLER's scope end.
//
// The condition is the literal `true`, so the producer arm runs on every
// iteration and `f(5) = P(5) = 5`; the total is 200 x 5 = 1000.
//
// RED on the base: 12800 B leaked in 200 allocations (199 on some runs). GREEN
// with the fix.
BEZEL_TEST(closure_call_param_mixed_borrow_arm_release_9478,
           issue_repro_callee_binds_the_mixed_merge_to_its_own_local) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(g: (int) -> int): int "
        "    var f := (if true then P else g); "
        "    return f(5); "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "1000\n");
}

// ROW 2 — the DIRECT-INVOCATION spelling: the callee invokes the merge
// itself, so nothing binds the merge to a local and the merge's own reference
// is given back by the DIRECT-CALL discharge (the
// `isPlusOneClosureConditionalOperand` gate of the chain-call release). The
// callee still holds nothing of the caller's closure past its return, so the
// caller's local keeps its own reference and releases it at its own scope
// end.
//
// The condition is the literal `true`, so `f(5) = P(5) = 5`; the total is
// 200 x 5 = 1000.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(closure_call_param_mixed_borrow_arm_release_9478,
           callee_invokes_the_mixed_merge_directly) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(g: (int) -> int): int "
        "    return (if true then P else g)(5); "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "1000\n");
}

// ROW 3 — the FORWARD spelling: §28.14 admits "passed on as an argument to
// another call-bounded parameter", so the callee may hand the merge on. The
// forwarded callee holds nothing past ITS call (the same walk, recursively),
// and the merge's reference is still the callee's own local's to discharge at
// the callee's scope end.
//
// The condition is the literal `true`, so `Sink` invokes `P(5) = 5`; the
// total is 200 x 5 = 1000.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(closure_call_param_mixed_borrow_arm_release_9478,
           callee_forwards_the_mixed_merge_to_another_call_bounded_parameter) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Sink(h: (int) -> int): int "
        "    return h(5); "
        "  end Sink; "
        "  static method Use(g: (int) -> int): int "
        "    var f := (if true then P else g); "
        "    return Program.Sink(f); "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "1000\n");
}
