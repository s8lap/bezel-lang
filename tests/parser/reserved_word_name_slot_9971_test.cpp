// Regression tests for issue #9971 — a RESERVED WORD used as a LAMBDA
// PARAMETER NAME or a POSITIONAL FIELD NAME must yield ONE diagnostic, AT
// the word, with no cascade. Plus the call-site regression the #9955 review
// found: `out <ident>` stays the call-site MARKER inside a declaration whose
// parameter is named `out`.
//
// §1.4 (v0.361): "Reserved words may not be used as identifiers, except for
// the contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out`, `ref` and `owned`
// among the unconditionally reserved words, and the two sibling grammar slots
// admit only an Identifier in the name slot: A.7's
// `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` and A.3's
// `PositionalField ::= Identifier ":" Type`.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0):
//
//   * `lambda(out: int) => 1` — `out` is ALSO A.7's FuncParamMods, so the
//     modifier branch swallowed the word before the name slot was read: the
//     diagnostic pointed at the ':' BEHIND the word ("expected lambda
//     parameter name", line 4 column 24) and named nothing.
//   * `record R(out: int);` — the name slot is not an Identifier, so the
//     generic "expected positional field name" was reported and the word was
//     NOT consumed: FIVE diagnostics followed ("expected ':' after positional
//     field name", "expected type name", "expected ')' to close positional /
//     primary-ctor list", "expected member visibility …").
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the word the author wrote, not the ':' behind it), and the ABSENCE of the
// cascade text.
//
// The call-site regression: the #9955 fix made `parseArgList` read a recorded
// reserved-word name in argument position, so the LEGAL call-site marker
// `G(out a)` inside a declaration whose parameter is named `out` was read as
// the name `out` followed by a stray `a` — SIX diagnostics instead of one
// (issue #9971; the #9955 review's finding).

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

// The issue's first repro, verbatim. The word `out` sits at line 4, column
// 21 of that line.
const char* kLambdaRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): int\n"
    "    var g := lambda(out: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end C;\n";

// The issue's second repro, verbatim. The word `out` sits at line 2, column
// 10 of that line.
const char* kPositionalFieldRepro =
    "module M;\n"
    "record R(out: int);\n";

// The #9955 review's regression probe (its p7): a declaration with an `out:`
// parameter whose body makes the LEGAL call-site `G(out a)`.
const char* kCallSiteMarkerRepro =
    "module P.X;\n"
    "public class Program\n"
    "  public static method F(out: int, ref y: int)\n"
    "    var a: int := 0;\n"
    "    G(out a);\n"
    "  end F;\n"
    "  public static method G(out x: int)\n"
    "    x := 1;\n"
    "  end G;\n"
    "  public static method Main()\n"
    "  end Main;\n"
    "end Program;\n";

// The diagnostics the declarations must carry, byte for byte.
const char* kExpectedLambda =
    "`out` is a reserved word and cannot be a lambda parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedPositionalField =
    "`out` is a reserved word and cannot be a positional field name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The A.4 slot's diagnostic — unchanged by this fix, but the regression row
// below asserts it, because the call-site marker must not cost the author a
// second diagnostic.
const char* kExpectedParam =
    "`out` is a reserved word and cannot be a parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeLambdaParamName = "expected lambda parameter name";
const char* kCascadePositionalFieldName = "expected positional field name";
const char* kCascadeColon = "expected ':' after positional field name";
const char* kCascadeTypeName = "expected type name";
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

// §1.4 / Appendix B.1 / A.7: a reserved word in the LAMBDA-PARAMETER name
// slot is ONE diagnostic, AT the word — pinned on the real AOT path (runAot).
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
//
// Pre-fix this program produced one error, but at the ':' behind the word
// ("expected lambda parameter name") and naming nothing.
BEZEL_TEST(reserved_word_name_slot_9971,
           lambda_parameter_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = runAot(kLambdaRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedLambda));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    // ONE diagnostic — the lambda's. The base produced one too, but it named
    // the wrong token and the wrong construct.
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedLambda) != std::string::npos);
    // The cascade is gone: the follow-on error may not appear.
    BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaParamName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// The per-diagnostic oracle (the neighbouring #9955 row's style): the error
// COUNT, the exact TEXT, and the LOCATION — the word the author wrote.
//
// Pre-fix this program produced one error at line 4, column 24 (the ':'
// behind the word); post-fix it produces one, at the word (line 4, column
// 21).
BEZEL_TEST(reserved_word_name_slot_9971,
           lambda_parameter_reserved_word_is_located_at_the_word_spec_1_4) {
    auto r = parseAll(kLambdaRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedLambda));
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{21});
}

// §1.4 / Appendix B.1 / A.3: a reserved word in the POSITIONAL-FIELD name
// slot is ONE diagnostic, AT the word.
//
// Pre-fix this program produced FIVE errors (the generic "expected positional
// field name" plus four follow-ons); post-fix it produces one.
BEZEL_TEST(reserved_word_name_slot_9971,
           positional_field_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = runAot(kPositionalFieldRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedPositionalField));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedPositionalField) != std::string::npos);
    // None of the four follow-on errors may appear.
    BEZEL_EXPECT_TRUE(
        blob.find(kCascadePositionalFieldName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeTypeName) == std::string::npos);
}

// The per-diagnostic oracle for the positional-field slot: the error COUNT,
// the exact TEXT, and the LOCATION — the word the author wrote.
//
// Pre-fix this program produced five errors, the first of them the generic
// "expected positional field name" at the word (line 2, column 10) and the
// rest follow-ons at the same spot; post-fix it produces one, naming the
// reserved word.
BEZEL_TEST(reserved_word_name_slot_9971,
           positional_field_reserved_word_is_located_at_the_word_spec_1_4) {
    auto r = parseAll(kPositionalFieldRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedPositionalField));
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{2});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{10});
}

// The call-site MARKER keeps its reading inside a declaration whose parameter
// is named `out`: A.4's ArgModifiers are `ref | out var? | out using var |
// scoped`, so `G(out a)` is the marker followed by the argument's expression —
// a LEGAL spelling that must not draw a cascade.
//
// Pre-fix (on the #9955 tip) this program produced SIX diagnostics: the
// declaration's own plus five behind the marker that was read as the name.
BEZEL_TEST(reserved_word_name_slot_9971,
           call_site_out_marker_stays_the_marker_inside_a_reserved_word_parameter_spec_1_4) {
    auto r = runAot(kCallSiteMarkerRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedParam));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    // ONE diagnostic — the declaration's. The #9955 tip produced SIX.
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedParam) != std::string::npos);
    // None of the marker's follow-on errors may appear.
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    BEZEL_EXPECT_TRUE(
        blob.find("expected ')' to close call argument list") ==
        std::string::npos);
}
