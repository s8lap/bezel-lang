// Regression tests for issue #10086 — an ILL-ORDERED parameter MODIFIER PAIR
// followed by a NAME (`ref owned x: int`, `owned out x: int`, `ref out x: int`)
// is read as the reserved word used as the NAME, so the name the author wrote
// is left over and the parameter list CASCADES: four diagnostics in a method
// parameter list, eight in a lambda parameter list.
//
// §22.3 (v0.361): "The combination `out owned` is the only modifier compound;
// the others are mutually exclusive." A.4's
// `ParamModifiers ::= "ref" | "out" "owned"? | "owned" | "scoped"` and A.5's
// `FuncParamMods ::= "ref" | "scoped" | "out" "owned"? | "owned"` (the set
// A.7's `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` uses — "Same
// set as the method-declaration ParamModifiers (§A.4)") therefore admit ONE
// modifier: `ref`, `out` (with the `owned` compound), `owned` or `scoped`.
//
// A name slot admits ONE word (A.4's `Identifier ":" Type`, A.7's
// `Identifier (":" Type)?`), so with a NAME behind the pair the pair cannot be
// the name slot's content: the author wrote a modifier PAIR the section does
// not admit, and the word behind it is the name.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0), the issue's literal repros: the
// modifier branch read ONE word, so the SECOND word fell into the name slot,
// was reported as the reserved word the author never wrote as a name, and the
// name behind it was left over.
//
//   met_ref_owned_x.bzl:3:23: reserved keyword `owned` cannot be used as a
//                         parameter name
//   met_ref_owned_x.bzl:3:29: expected ':' after parameter name
//   met_ref_owned_x.bzl:3:30: expected ')' to close parameter list
//   met_ref_owned_x.bzl:3:35: expected expression
//
//   lam_ref_owned_x.bzl:4:25: `owned` is a reserved word and cannot be a
//                          lambda parameter name (§1.4, Appendix B.1); rename it
//   lam_ref_owned_x.bzl:4:31: expected ')' to close lambda parameter list
//   lam_ref_owned_x.bzl:4:31: expected '=>' in lambda expression
//   lam_ref_owned_x.bzl:4:32: expected ';' after local declaration
//   lam_ref_owned_x.bzl:4:32: expected expression
//   lam_ref_owned_x.bzl:4:37: expected ';' after expression statement
//   lam_ref_owned_x.bzl:4:37: expected expression
//   lam_ref_owned_x.bzl:4:39: expected expression
//
// Post-fix the issue's repros are ONE diagnostic each, AT the pair's FIRST
// word, naming the pair:
//
//   met_ref_owned_x.bzl:3:19: `ref owned` is not a valid parameter modifier —
//                         `out owned` is the only modifier compound (§22.3);
//                         keep one modifier
//   lam_ref_owned_x.bzl:4:21: `ref owned` is not a valid lambda parameter
//                          modifier — `out owned` is the only modifier compound
//                          (§22.3); keep one modifier
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the pair's FIRST word, not the reserved word behind it), and the ABSENCE of
// the cascade text.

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

// The issue's first repro, verbatim: an ILL-ORDERED modifier pair followed by
// a NAME in A.4's ParamList. The pair's first word (`ref`) sits at line 3,
// column 19 of that line.
const char* kParamRepro =
    "module M;\n"
    "class C\n"
    "  public method F(ref owned x: int)\n"
    "  end F;\n"
    "end C;\n";

// The issue's other named pairs in the METHOD slot: `owned out x: int` (the
// `owned` at line 3, column 19) and `ref out x: int` (the `ref` at line 3,
// column 19). `out owned x: int` is NOT one of them — that is §22.3's
// compound, and it stays legal.
const char* kParamOwnedOutRepro =
    "module M;\n"
    "class C\n"
    "  public method F(owned out x: int)\n"
    "  end F;\n"
    "end C;\n";

const char* kParamRefOutRepro =
    "module M;\n"
    "class C\n"
    "  public method F(ref out x: int)\n"
    "  end F;\n"
    "end C;\n";

// The issue's second repro, verbatim: the same shape in A.7's LambdaParam.
// The pair's first word (`ref`) sits at line 4, column 21 of that line.
const char* kLambdaRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): int\n"
    "    var g := lambda(ref owned x: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end C;\n";

// The same shape in the LAMBDA slot with the `owned out` pair (the `owned` at
// line 4, column 21).
const char* kLambdaOwnedOutRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): int\n"
    "    var g := lambda(owned out x: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end C;\n";

// The diagnostics the parameter lists must carry, byte for byte.
const char* kExpectedParam =
    "`ref owned` is not a valid parameter modifier \xe2\x80\x94 `out owned` is "
    "the only modifier compound (\xc2\xa7""22.3); keep one modifier";

const char* kExpectedParamOwnedOut =
    "`owned out` is not a valid parameter modifier \xe2\x80\x94 `out owned` is "
    "the only modifier compound (\xc2\xa7""22.3); keep one modifier";

const char* kExpectedParamRefOut =
    "`ref out` is not a valid parameter modifier \xe2\x80\x94 `out owned` is "
    "the only modifier compound (\xc2\xa7""22.3); keep one modifier";

const char* kExpectedLambda =
    "`ref owned` is not a valid lambda parameter modifier \xe2\x80\x94 `out "
    "owned` is the only modifier compound (\xc2\xa7""22.3); keep one modifier";

const char* kExpectedLambdaOwnedOut =
    "`owned out` is not a valid lambda parameter modifier \xe2\x80\x94 `out "
    "owned` is the only modifier compound (\xc2\xa7""22.3); keep one modifier";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeParamName = "reserved keyword `owned` cannot be used as a parameter name";
const char* kCascadeLambdaParamName =
    "`owned` is a reserved word and cannot be a lambda parameter name";
const char* kCascadeAfterParamName = "expected ':' after parameter name";
const char* kCascadeCloseParamList = "expected ')' to close parameter list";
const char* kCascadeCloseLambdaList = "expected ')' to close lambda parameter list";
const char* kCascadeLambdaArrow = "expected '=>' in lambda expression";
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

// The 200 iterations every row runs (CLAUDE.md: "one-shot leak repros (loop
// 50-500x)"). The program is REJECTED, so it never runs: the loop is the
// window over the reject path itself — the parser reads the modifier pair and
// reports it 200 times over.
constexpr int kIterations = 200;

}  // namespace

// §22.3 / A.4: an ILL-ORDERED modifier PAIR followed by a NAME in a METHOD
// parameter list is ONE diagnostic, AT the pair's first word — pinned on the
// real AOT path (runAot).
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
//
// Pre-fix this program produced FOUR errors: the first named the reserved
// word `owned` as the parameter's NAME — the opposite of what the author
// wrote — and three followed-ons cascaded behind it.
BEZEL_TEST(ill_ordered_modifier_pair_10086,
           param_ill_ordered_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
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
        // The cascade is gone: none of the follow-on errors may appear, and
        // the reserved word is no longer reported as the author's name.
        BEZEL_EXPECT_TRUE(blob.find(kCascadeParamName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeAfterParamName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseParamList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// §22.3 / A.4: the `owned out` PAIR is not the compound either ("the
// combination `out owned` is the only modifier compound; the others are
// mutually exclusive"), so it is ONE diagnostic at the `owned`.
//
// Pre-fix this program produced FOUR errors, the first naming the `out` as
// the parameter's name.
BEZEL_TEST(ill_ordered_modifier_pair_10086,
           param_owned_out_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kParamOwnedOutRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedParamOwnedOut));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
        BEZEL_EXPECT_TRUE(blob.find(kExpectedParamOwnedOut) != std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeAfterParamName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseParamList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// §22.3 / A.4: the `ref out` PAIR is not the compound either, so it is ONE
// diagnostic at the `ref`.
//
// Pre-fix this program produced FOUR errors, the first naming the `out` as
// the parameter's name.
BEZEL_TEST(ill_ordered_modifier_pair_10086,
           param_ref_out_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kParamRefOutRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedParamRefOut));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
        BEZEL_EXPECT_TRUE(blob.find(kExpectedParamRefOut) != std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeAfterParamName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseParamList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// §22.3 / A.7: the same ILL-ORDERED pair followed by a NAME in a LAMBDA
// parameter list is ONE diagnostic, AT the pair's first word.
//
// Pre-fix this program produced EIGHT errors: the first named the reserved
// word `owned` as the lambda parameter's name and seven followed-ons cascaded
// behind it.
BEZEL_TEST(ill_ordered_modifier_pair_10086,
           lambda_ill_ordered_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kLambdaRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedLambda));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        // ONE diagnostic — the lambda parameter's.
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
        BEZEL_EXPECT_TRUE(blob.find(kExpectedLambda) != std::string::npos);
        // The cascade is gone: none of the follow-on errors may appear.
        BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaParamName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseLambdaList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaArrow) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// §22.3 / A.7: the `owned out` PAIR in a LAMBDA parameter list is ONE
// diagnostic at the `owned`.
//
// Pre-fix this program produced EIGHT errors, the first naming the `out` as
// the lambda parameter's name.
BEZEL_TEST(ill_ordered_modifier_pair_10086,
           lambda_owned_out_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kLambdaOwnedOutRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedLambdaOwnedOut));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
        BEZEL_EXPECT_TRUE(blob.find(kExpectedLambdaOwnedOut) != std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseLambdaList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaArrow) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// The per-diagnostic oracle (the neighbouring #9971 / #9994 / #10078 rows'
// style): the error COUNT, the exact TEXT, and the LOCATION — the pair's
// FIRST word.
//
// Pre-fix this program produced four errors, the first at line 3, column 23
// (the reserved word behind the pair); post-fix it produces one, at line 3,
// column 19 (the pair's first word).
BEZEL_TEST(ill_ordered_modifier_pair_10086,
           param_ill_ordered_pair_is_located_at_the_first_word_spec_22_3) {
    auto r = parseAll(kParamRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedParam));
    // Line 3, column 19 — the `ref` token, the pair's FIRST word. Pre-fix the
    // diagnostic pointed at line 3, column 23 (the `owned` behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{19});
}

// The per-diagnostic oracle for the LAMBDA PARAMETER slot.
//
// Pre-fix this program produced eight errors, the first at line 4, column 25
// (the reserved word behind the pair); post-fix it produces one, at line 4,
// column 21 (the pair's first word).
BEZEL_TEST(ill_ordered_modifier_pair_10086,
           lambda_ill_ordered_pair_is_located_at_the_first_word_spec_22_3) {
    auto r = parseAll(kLambdaRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedLambda));
    // Line 4, column 21 — the `ref` token, the pair's FIRST word. Pre-fix the
    // diagnostic pointed at line 4, column 25 (the `owned` behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{21});
}
