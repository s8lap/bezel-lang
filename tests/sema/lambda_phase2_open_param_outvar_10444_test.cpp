// fix #10444 (§14.5 phase 1 / phase 2, §27.4, §22.5, v0.361) — the
// §14.5 phase-2 failure a lambda closed only by a LATER lambda's return
// must be reported in the INLINE `out var` (and `out _` discard) spelling
// too: the ORDER rule kept the call's arguments in TEXTUAL order there, so
// the phase-2 decision was taken with an INCOMPLETE phase-1 binding set, the
// failure was never reported, the lambda was left UNTYPED and the program
// was compiled clean and SEGFAULTED.
//
// THE DEFECT (#10444).  #10073 (be4b7d7f8, 867d56b71) made the DIRECT
// shape a compile error:
//
//   G.Two2(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3)
//
// §14.5 phase 2 (v0.361): "For each lambda-literal argument in argument
// order: the bindings established so far are substituted into its
// parameter's function type; if every parameter position of the lambda is
// then closed, the lambda's parameters take those types … A later
// function-typed argument may use bindings an earlier one produced. … If a
// lambda's parameter positions are still open after this phase, inference
// fails: annotate the lambda's parameters or supply explicit type
// arguments."
//
// The ORDER rule (§8394) switches the phase-2 deferral OFF for the whole
// call when any argument is an inline `out var` declaration (or an `out _`
// discard): the inline declaration puts a name in scope, and visiting it
// before an earlier lambda would let that lambda's body see it.  With the
// deferral off, the phase-2 lambdas were visited in TEXTUAL order — at a
// lambda's turn the arguments AFTER it had not been visited yet, so their
// phase-1 bindings were unknown — and the phase-2 report never ran.
//
// MEASURED on `r30-c1` (the R45 base): the issue's literal repro COMPILED
// CLEAN and the binary SEGFAULTED (`AddressSanitizer: SEGV on unknown
// address 0x000000000008` — the same address as #10073's repro; the lambda
// is lowered at the placeholder and the program reads through it).  The
// `out _` discard spelling failed identically (rc 139).
//
// THE FIX.  The phase-2 DECISION for such a call is taken after EVERY
// argument of the call has been visited, with the phase-1 bindings computed
// over ALL of them — §14.5's phase order: phase 1 completes over ALL the
// arguments BEFORE phase 2 starts.  The report is the one #10073's fix
// reports, at the lambda whose parameter position is still open at its own
// turn.
//
// THE ROWS.  Both rows below are RED on the base (with the src file
// reverted and `--no-results-cache`): the programs COMPILE CLEAN on the
// base, so `!r.ran` fails and no diagnostic is found.
//
// The ADMITTING TWINS of these shapes — the same call with the arguments in
// the order that binds first, and the same call with the parameter
// annotated — are NOT gtest rows: they are green on the base AND on the
// fix, so they pin nothing as a regression test (lane contract §7).  They
// are filed as corpus candidates instead:
//   /var/tmp/bezel-scratch/r45-m83-later-lambda-close/probes/corpus-candidates/
//     lambda_phase2_outvar_inorder_positional.bzl
//     lambda_phase2_outvar_annotated_param.bzl
//     lambda_phase2_outdiscard_inorder_positional.bzl

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// ---------------------------------------------------------------------------
// The issue's literal repro.  `Two2`'s FIRST parameter is the one whose type
// parameter `R` only the SECOND lambda's return binds, and the call carries
// an inline `out var` declaration:
//
//   line  4:  ... Two2<T, R>(g: (R) -> string, f: (T) -> R, x: T, out n: int): string
//   line 10:  G.Two2(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3, out var n)
//
// At `g`'s turn the only binding established so far is `T := int` (phase 1,
// from the literal `3`), so `g`'s parameter position `(R)` is still OPEN —
// `R` is bound only by `f`'s return, and `f` is a LATER argument.  The phase
// does not revisit `g`, so `g`'s parameter position stays open and the
// phase's closing sentence fires: inference fails.
// ---------------------------------------------------------------------------
const char* kRepro =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Two2<T, R>(g: (R) -> string, f: (T) -> R, x: T, out n: int): string\n"
    "    n := 1;\n"
    "    return g(f(x));\n"
    "  end Two2;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"[\" + G.Two2(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3, out var n) + \"]\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// ---------------------------------------------------------------------------
// The same call with an `out _` DISCARD instead of the inline declaration.
// The discard switches the phase-2 deferral off for the whole call too (it
// is an argument with no value), so the same shape was accepted and
// SEGFAULTED (rc 139, measured).
// ---------------------------------------------------------------------------
const char* kReproDiscard =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Two2<T, R>(g: (R) -> string, f: (T) -> R, x: T, out n: int): string\n"
    "    n := 1;\n"
    "    return g(f(x));\n"
    "  end Two2;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"[\" + G.Two2(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3, out _) + \"]\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

} // namespace

// ---------------------------------------------------------------------------
// (1) The issue's literal repro, in the inline `out var` spelling.  §14.5
// phase 2's closing sentence: the lambda's parameter position is still open
// at its own turn, so inference fails — the diagnostic names the lambda's
// parameter (`r`), the open type parameter (`R`), and the phase's remedies.
//
// RED on the base: the program COMPILES CLEAN (and the binary SEGFAULTS).
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_phase2_open_param_outvar_10444,
           an_inline_out_declaration_does_not_hide_the_phase2_failure_14_5) {
    auto r = runAot(kRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the parameter `r` of this lambda cannot be typed"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the callee's type parameter `R` is still free at this "
           "argument's turn"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "annotate the lambda's parameter, or supply explicit type "
           "arguments"));
}

// ---------------------------------------------------------------------------
// (2) The same call with an `out _` discard.  The ORDER rule switches the
// phase-2 deferral off for the whole call there too, so the same phase-2
// failure must be reported.
//
// RED on the base: the program COMPILES CLEAN (and the binary SEGFAULTS).
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_phase2_open_param_outvar_10444,
           an_out_discard_does_not_hide_the_phase2_failure_14_5) {
    auto r = runAot(kReproDiscard);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the parameter `r` of this lambda cannot be typed"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the callee's type parameter `R` is still free at this "
           "argument's turn"));
}
