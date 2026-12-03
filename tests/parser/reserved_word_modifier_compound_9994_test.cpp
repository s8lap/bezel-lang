// Regression tests for issue #9994 — the `out owned` MODIFIER COMBINATION in
// a parameter list (A.4) and in a lambda parameter (A.7) swallows the second
// word, so the diagnostic said "expected parameter name" / "expected lambda
// parameter name" AT the ':' behind it and named nothing about the reserved
// word.
//
// §1.4 (v0.361): "Reserved words may not be used as identifiers, except for
// the contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `owned` among the
// unconditionally reserved words, and the two name slots admit only an
// Identifier: A.4's `Param ::= ParamModifiers? Identifier ":" Type` and A.7's
// `LambdaParam ::= FuncParamMods? Identifier (":" Type)?`.
//
// §22.3 (v0.361): `out owned` is the ONLY modifier compound — A.4's
// `ParamModifiers ::= "ref" | "out" "owned"? | "owned" | "scoped"` and A.5's
// `FuncParamMods ::= "ref" | "scoped" | "out" "owned"? | "owned"` (the set
// A.7's LambdaParam uses — "Same set as the method-declaration ParamModifiers
// (§A.4)") spell it the same way — so the `owned` after `out` is the
// compound's second half, and the compound is always followed by the NAME it
// modifies.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0): the modifier branch swallowed the
// compound's `owned`, so the name slot was left empty, the ':' that the name
// slot requires was read as the name, and the diagnostic pointed at THAT ':'.
//
//   param_out_owned.bzl:3:28: expected parameter name
//   lambda_out_owned.bzl:4:30: expected lambda parameter name
//
// The reading is AMBIGUOUS — the compound `out owned` with a MISSING name, or
// the modifier `out` with the reserved word `owned` as the NAME — and the
// COMPLETE production is the latter: `out` as the modifier, `owned` as the
// name and the ':' as the name slot's own token. The reserved-word reading
// wins, and the diagnostic names the word.
//
// Post-fix the issue's repros are ONE diagnostic each, AT the word:
//
//   param_out_owned.bzl:3:23: `owned` is a reserved word and cannot be a
//                         parameter name (§1.4, Appendix B.1); rename it
//   lambda_out_owned.bzl:4:25: `owned` is a reserved word and cannot be a
//                          lambda parameter name (§1.4, Appendix B.1); rename it
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the word the author wrote, not the ':' behind it), and the ABSENCE of the
// cascade text — the #9955 / #9971 / #9983 shape.

#include <cstddef>
#include <cstdint>
#include <string>

#include "support/Diagnostic.hpp"     // DiagnosticEngine — the rows' oracle
#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"    // runAot — the real bezelc AOT oracle
#include "support/parse_support.hpp"  // parseAll — the per-diagnostic oracle
#include "test_harness.hpp"

using bezel::test::parseAll;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// The issue's first repro, verbatim: the `out owned` MODIFIER COMBINATION in
// A.4's ParamList. The word `owned` sits at line 3, column 23 of that line.
const char* kParamRepro =
    "module D01;\n"
    "public class Program\n"
    "  public method F(out owned: int)\n"
    "  end F;\n"
    "end Program;\n";

// The issue's second repro, verbatim: the same combination in A.7's
// LambdaParam. The word `owned` sits at line 4, column 25 of that line.
const char* kLambdaRepro =
    "module D02;\n"
    "public class Program\n"
    "  public method F(): int\n"
    "    var g := lambda(out owned: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end Program;\n";

// The diagnostics the declarations must carry, byte for byte.
const char* kExpectedParam =
    "`owned` is a reserved word and cannot be a parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedLambda =
    "`owned` is a reserved word and cannot be a lambda parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeParamName = "expected parameter name";
const char* kCascadeLambdaParamName = "expected lambda parameter name";
const char* kCascadeExpression = "expected expression";

// The number of non-empty lines in the captured compiler stderr. The driver
// renders each diagnostic as "path:line:col: message" and prints NOTHING else
// (Driver.cpp's renderDiagnostic), so this is the diagnostic count.
std::size_t countDiagnosticLines(const std::string& blob) {
    std::size_t count = 0;
    std::size_t pos = 0;
    while (pos < blob.size()) {
        std::size_t eol = blob.find('\n', pos);
        if (eol == std::string::npos) eol = blob.size();
        if (eol > pos) ++count;
        pos = eol + 1;
    }
    return count;
}

}  // namespace

// §1.4 / Appendix B.1 / A.4: the `out owned` COMBINATION in a parameter list
// is ONE diagnostic, AT the word — pinned on the real AOT path (runAot).
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
//
// Pre-fix this program produced one error, but at the ':' behind the word
// ("expected parameter name") and naming nothing about the reserved word.
BEZEL_TEST(reserved_word_modifier_compound_9994,
           param_modifier_compound_swallowed_word_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = runAot(kParamRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedParam));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    // ONE diagnostic — the parameter's.
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedParam) != std::string::npos);
    // The mis-pointed diagnostic is gone.
    BEZEL_EXPECT_TRUE(blob.find(kCascadeParamName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// §1.4 / Appendix B.1 / A.7: the same COMBINATION in a LAMBDA PARAMETER is ONE
// diagnostic, AT the word.
//
// Pre-fix this program produced one error, but at the ':' behind the word
// ("expected lambda parameter name") and naming nothing about the reserved
// word.
BEZEL_TEST(reserved_word_modifier_compound_9994,
           lambda_modifier_compound_swallowed_word_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = runAot(kLambdaRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedLambda));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    // ONE diagnostic — the lambda parameter's.
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedLambda) != std::string::npos);
    // The mis-pointed diagnostic is gone.
    BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaParamName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// The per-diagnostic oracle (the neighbouring #9955 / #9971 rows' style): the
// error COUNT, the exact TEXT, and the LOCATION — the word the author wrote.
//
// Pre-fix this program produced one error at line 3, column 28 (the ':' behind
// the word); post-fix it produces one, at the word (line 3, column 23).
BEZEL_TEST(reserved_word_modifier_compound_9994,
           param_modifier_compound_swallowed_word_is_located_at_the_word_spec_1_4) {
    auto r = parseAll(kParamRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedParam));
    // Line 3, column 23 — the `owned` token. Pre-fix the diagnostic pointed at
    // line 3, column 28 (the ':' behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{23});
}

// The per-diagnostic oracle for the LAMBDA PARAMETER slot.
//
// Pre-fix this program produced one error at line 4, column 30 (the ':' behind
// the word); post-fix it produces one, at the word (line 4, column 25).
BEZEL_TEST(reserved_word_modifier_compound_9994,
           lambda_modifier_compound_swallowed_word_is_located_at_the_word_spec_1_4) {
    auto r = parseAll(kLambdaRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedLambda));
    // Line 4, column 25 — the `owned` token. Pre-fix the diagnostic pointed at
    // line 4, column 30 (the ':' behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{25});
}
