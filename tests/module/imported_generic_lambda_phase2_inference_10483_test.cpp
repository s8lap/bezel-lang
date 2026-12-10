// Module — §14.5 phase 2 / §2.8.2 clause 1 / §27.4 / #10483: the §14.5
// phase-2 lambda inference runs over an IMPORTED generic callee exactly as it
// runs over a local one.
//
// THE RULES.
//   §2.8.2 clause 1 (v0.361): an imported declaration has the SAME surface as
//   the declaration it was exported from — the module boundary does not change
//   whether a rule applies.
//   §14.5 (v0.361) phase 2: "For each lambda-literal argument in argument
//   order: the bindings established so far are substituted into its
//   parameter's function type; if every parameter position of the lambda is
//   then closed, the lambda's parameters take those types ... If a lambda's
//   parameter positions are still open after this phase, inference fails:
//   annotate the lambda's parameters or supply explicit type arguments."
//   §27.4 (v0.361): the omitted annotation takes the target's parameter type.
//
// THE DEFECT (#10483, MEASURED on the base `r30-c1` @ 7818b116a). The
// call-argument visitor's §14.5 phase-2 pass read the callee's formal list
// and its formal TYPES through `calleeMd2` — the callee's `ast::MethodDecl` —
// and an IMPORTED method has NONE: `ModuleLoader::convertMember` rebuilds a
// bare `sema::MethodSymbol`, whose formal types survive only as
// `ParameterSymbol::resolvedDeclType` (#2657's both-sources note). So the
// phase's own eligibility test (`!calleeMd2`) was FALSE for every imported
// callee, and with it the whole phase-2 machinery:
//   * the IN-ORDER call compiled clean and printed an EMPTY line — the
//     un-annotated lambda argument was left UNTYPED and lowered at the
//     placeholder; the same callee declared in the SAME module prints `31`;
//   * the REVERSED call — the #10073 phase-2 failure — was ACCEPTED SILENTLY:
//     there was no §14.5 diagnostic at all.
//
// THE FIX. The phase-2 pass reads the callee's formal COUNT and its formal
// TYPES from BOTH sources (the local `ast::MethodDecl`, the imported
// `MethodSymbol`), and its phase-1 unification runs over the imported
// signature's RESOLVED `TypeRef` — the TypeRef-side twin of `unifyArgSubst`
// (`unifyReturnAgainstTarget`, the unifier the imported phase-1 channel in
// `typeCall` already binds through) — when there is no AST to walk.
//
// THE ROWS. All three are RED on the base (the `src/` files reverted, the
// test binary rebuilt, `--no-results-cache`):
//   * rows 1 and 3: the program COMPILES and prints an EMPTY line, so the
//     expected `31` is not there;
//   * row 2: the program COMPILES CLEAN (no diagnostic), so
//     `failedAtCompileTimeWithRealLocation` fails.
//
// The base-green controls — the SAME-MODULE twins and the ANNOTATED
// spellings, green on the base AND on the fix — are NOT gtest rows (lane
// contract §7: a row that is green on the base pins nothing). They travel as
// conformance-corpus candidates:
//   /var/tmp/bezel-scratch/r45-m114-lambda-infer-xmod-open/probes/corpus-candidates/
//     imported_generic_lambda_inorder_annotated.bzl
//     imported_generic_lambda_reversed_annotated.bzl
//     same_module_generic_lambda_inorder.bzl
//     same_module_generic_lambda_reversed_annotated.bzl

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported library. `Fwd` is the IN-ORDER shape (§14.5 phase 2 types its
// lambda arguments left to right, and the FIRST lambda's parameter `T` is
// closed by the `x: T` argument that follows it); `Rev` is the REVERSED one
// (the FIRST lambda's parameter `R` is closed only by a LATER lambda's
// return, which §14.5's phase order does not reach back to).
const char* kLib =
    "module U10483; "
    "public class G10483 "
    "  public static method Rev<T, R>(g: (R) -> string, f: (T) -> R, x: T): string "
    "    return g(f(x)); "
    "  end Rev; "
    "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string "
    "    return g(f(x)); "
    "  end Fwd; "
    "end G10483;";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10483; "
        "import System; "
        "import U10483; "
        "public class Program10483 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10483;";
    return runAotModules({ModuleSource{"U10483", kLib},
                          ModuleSource{"M10483", mainSrc}},
                         "M10483");
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10483(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash10483(const JitResult& r, int exitCode,
                      const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10483(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10483(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10483(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

} // namespace

// ROW 1 — the issue's literal repro: the IN-ORDER call to an IMPORTED
// generic callee.  Base: compiles, prints an EMPTY line.  Fixed: `31`.
BEZEL_TEST(module_imported_generic_lambda_phase2_inference_10483,
           an_imported_generic_callee_types_its_lambda_arguments_in_order_14_5) {
    auto r = runMain(
        "    Console.WriteLine(G10483.Fwd(lambda(v) => v * 10, "
        "lambda(r) => (r + 1).ToString(), 3)); ");
    didNotCrash10483(r, 0, "31\n");
}

// ROW 2 — the issue's literal repro, REVERSED: the first lambda's parameter
// `R` is closed only by a LATER lambda's return, so §14.5 phase 2's closing
// sentence fires: inference fails.  The same call to a SAME-MODULE callee is
// rejected (the #10073 row).  Base: compiles CLEAN, no diagnostic.
BEZEL_TEST(module_imported_generic_lambda_phase2_inference_10483,
           an_imported_generic_callee_rejects_the_reversed_lambda_order_14_5) {
    auto r = runMain(
        "    Console.WriteLine(G10483.Rev(lambda(r) => (r + 1).ToString(), "
        "lambda(v) => v * 10, 3)); ");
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

// ROW 3 — the same call, 200 times: the §28.9 disposal obligation of every
// call is discharged, and LeakSanitizer counts nothing.  Base: prints 200
// EMPTY lines.
BEZEL_TEST(module_imported_generic_lambda_phase2_inference_10483,
           the_imported_generic_callee_leaks_nothing_over_200_calls_14_5) {
    auto r = runMain(
        "    for var i in 0..<200 do "
        "      Console.WriteLine(G10483.Fwd(lambda(v) => v * 10, "
        "lambda(r) => (r + 1).ToString(), 3)); "
        "    end for; ");
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "31\n";
    didNotCrash10483(r, 0, expected);
    assertNoLeak10483(r);
}
