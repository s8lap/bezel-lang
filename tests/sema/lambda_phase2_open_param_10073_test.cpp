// fix #10073 (§14.5 phase 2, §27.4, §22.5, v0.361) — a lambda-literal
// argument whose parameter type is closed only by a LATER lambda's return is
// a compile error, not an untyped lambda lowered at the placeholder.
//
// THE DEFECT (#10073).  §14.5 phase 2 is ONE left-to-right pass over the
// call's lambda-literal arguments:
//
//   "2. Function-typed arguments, left to right. For each lambda-literal
//    argument in argument order: the bindings established so far are
//    substituted into its parameter's function type; if every parameter
//    position of the lambda is then closed, the lambda's parameters take
//    those types … A later function-typed argument may use bindings an
//    earlier one produced. … If a lambda's parameter positions are still
//    open after this phase, inference fails: annotate the lambda's
//    parameters or supply explicit type arguments." (§14.5)
//
// "Then" is that lambda's own turn, and the phase states no second visit; its
// only cross-argument rule points ONE way ("A later function-typed argument
// may use bindings an EARLIER one produced"), so a binding a later argument
// produces never reaches back to an earlier lambda.  The owner ruled
// (2026-12-02) that this is READING 1: a lambda that is not closed at its own
// turn is never revisited, so the phase's closing sentence fires at that
// lambda.
//
// MEASURED on `r30-c1` (the R45 base): the issue's literal repro COMPILED
// CLEAN and the program SEGFAULTED (`AddressSanitizer: SEGV on unknown
// address 0x000000000008`; without the `"[" + … + "]"` wrapper it printed an
// empty line).  The lambda was left UNTYPED and lowered at the placeholder —
// the accepted-then-SEGV path the ruling calls "the defect under either
// reading".  The NAMED spelling of the same call (the binding argument
// written after the lambda it closes) failed identically.
//
// THE FIX.  The call-argument visitor's phase-2 pass now reports the phase-2
// failure at the lambda whose substituted parameter type is still open at its
// own turn: it names the lambda's parameter and the open type parameter, and
// gives the remedies §14.5's closing sentence lists.
//
// THE ROWS.  Both rows below are RED on the base (with the src files
// reverted and `--no-results-cache`): the programs COMPILE CLEAN on the base,
// so `!r.ran` fails and no diagnostic is found.
//
// The ADMITTING TWINS of these shapes — the same call with the arguments in
// the order that binds first, and the same call with the parameter annotated
// or the type arguments supplied — are NOT gtest rows: they are green on the
// base AND on the fix, so they pin nothing as a regression test (lane
// contract §7).  They are filed as corpus candidates instead:
//   /var/tmp/bezel-scratch/r45-m13-transitive-generic/probes/corpus-candidates/
//     lambda_phase2_inorder_positional.bzl
//     lambda_phase2_inorder_named.bzl
//     lambda_phase2_annotated_param.bzl
//     lambda_phase2_explicit_type_arguments.bzl

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot — AOT harness
#include "test_harness.hpp"

#include <regex>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The line of the diagnostic whose text contains `needle`.  `runAot` packs a
// genuine rejection's whole captured stderr into ONE Diagnostic at
// SourceLocation{0,0}, so the line is read back out of the message TEXT
// (the `<path>:<line>:<col>:` prefix the driver prints).
int diagnosticLineFor(const JitResult& r, const std::string& needle) {
    static const std::regex kLoc(R"(:(\d+):(\d+):)");
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t start = 0;
        while (start <= d.message.size()) {
            const std::size_t nl = d.message.find('\n', start);
            const std::string text = d.message.substr(
                start, nl == std::string::npos ? std::string::npos : nl - start);
            if (text.find(needle) != std::string::npos) {
                std::smatch m;
                if (std::regex_search(text, m, kLoc))
                    return std::stoi(m[1].str());
                return 0;
            }
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    }
    return 0;
}

// ---------------------------------------------------------------------------
// The issue's literal repro.  `Two2`'s FIRST parameter is the one whose type
// parameter `R` only the SECOND lambda's return binds:
//
//   line  4:  ... Two2<T, R>(g: (R) -> string, f: (T) -> R, x: T): string
//   line 10:  G.Two2(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3)
//
// At `g`'s turn the only binding established so far is `T := int` (phase 1,
// from the literal `3`), so `g`'s parameter position `(R)` is still OPEN —
// `R` is bound only by `f`'s return, and `f` is a LATER argument.  The phase
// does not revisit `g`, so `g`'s parameter position stays open and the phase's
// closing sentence fires: inference fails.
// ---------------------------------------------------------------------------
const char* kRepro =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Two2<T, R>(g: (R) -> string, f: (T) -> R, x: T): string\n"
    "    return g(f(x));\n"
    "  end Two2;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"[\" + G.Two2(lambda(r) => (r + 1).ToString(), lambda(v) => v * 10, 3) + \"]\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// ---------------------------------------------------------------------------
// The same call, NAMED, with the binding argument written AFTER the lambda it
// closes.  §22.5 binds a named argument to its parameter, and the phase's
// order is the call-site TEXTUAL order (named arguments included), so the
// reversal fails the same way — at the `g` lambda.
//
//   line 10:  G.Two(x := 3, g := lambda(r) => (r + 1).ToString(), f := lambda(v) => v * 10)
// ---------------------------------------------------------------------------
const char* kReproNamed =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Two<T, R>(f: (T) -> R, g: (R) -> string, x: T): string\n"
    "    return g(f(x));\n"
    "  end Two;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"[\" + G.Two(x := 3, g := lambda(r) => (r + 1).ToString(), f := lambda(v) => v * 10) + \"]\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

} // namespace

// ---------------------------------------------------------------------------
// (1) The issue's literal repro.  §14.5 phase 2's closing sentence: the
// lambda's parameter position is still open at its own turn, so inference
// fails — the diagnostic names the lambda's parameter (`r`), the open type
// parameter (`R`), and the phase's remedies.
//
// RED on the base: the program COMPILES CLEAN (and the binary SEGFAULTS).
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_phase2_open_param_10073,
           a_lambda_closed_only_by_a_later_lambda_is_rejected_14_5) {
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
    // The diagnostic lands at the lambda's own parameter (line 10).
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "cannot be typed"), 10);
}

// ---------------------------------------------------------------------------
// (2) The same call, NAMED, with the binding argument written after the
// lambda it closes.  The order is the call-site TEXTUAL order (§14.5 phase 2,
// §22.5), so the reversed spelling fails at the `g` lambda — and the
// diagnostic names the named call's own remedy (write the binding argument
// first).
//
// RED on the base: the program COMPILES CLEAN (and the binary SEGFAULTS).
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_phase2_open_param_10073,
           the_named_reversal_of_the_same_call_is_rejected_too_14_5) {
    auto r = runAot(kReproNamed);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the parameter `r` of this lambda cannot be typed"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the callee's type parameter `R` is still free at this "
           "argument's turn"));
    // The named call's own remedy (§14.5's argument order is textual).
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "or write the argument that binds `R` first"));
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "cannot be typed"), 10);
}
