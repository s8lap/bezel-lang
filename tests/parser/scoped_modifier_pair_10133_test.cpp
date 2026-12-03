// Regression tests for issue #10133 — the CONTEXTUAL modifier `scoped` in
// front of ANOTHER modifier word (`scoped owned item: Widget`) is read with
// `scoped` as the NAME, so the rest of the slot cascades: three diagnostics in
// a method parameter list.
//
// §22.3 (v0.361): "The combination `out owned` is the only modifier compound;
// the others are mutually exclusive." A.4's
// `ParamModifiers ::= "ref" | "out" "owned"? | "owned" | "scoped"` (and A.5's
// FuncParamMods, the set A.7's `LambdaParam ::= FuncParamMods? Identifier
// (":" Type)?` uses) therefore admit ONE modifier.
//
// `scoped` is CONTEXTUAL (Appendix B.2): it is lexed as an Identifier, so it
// is the modifier exactly when a NAME follows it (issue #10014). When a
// RESERVED word follows it instead, `scoped` cannot be the name — the name
// slot admits an Identifier only (A.4's `Identifier ":" Type`, A.7's
// `Identifier (":" Type)?`), and §1.4 (v0.361) says "Reserved words may not be
// used as identifiers". So the slot's only reading left is the modifier PAIR,
// which §22.3 rejects — and the pair, not the word behind it, is the
// mistake.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0), the issue's literal repro — the
// issue's own measurement, byte for byte:
//
//   rs:6:30: expected ':' after parameter name
//   rs:6:40: expected ')' to close parameter list
//   rs:6:48: expected expression
//
// Post-fix the issue's repro is ONE diagnostic, AT the pair's FIRST word
// (`scoped`, line 6, column 23), naming the pair:
//
//   rs:6:23: `scoped owned` is not a valid parameter modifier — `out owned`
//           is the only modifier compound; the others are mutually exclusive
//           (§22.3); keep one modifier
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the pair's FIRST word) and the ABSENCE of the cascade text.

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

// The issue's literal repro, verbatim: the CONTEXTUAL modifier `scoped` in
// front of another modifier word in A.4's ParamList. The pair's first word
// (`scoped`) sits at line 6, column 23 of that line.
const char* kParamRepro =
    "module M;\n"
    "public class Widget\n"
    "end Widget;\n"
    "\n"
    "public class Registry\n"
    "  public method Store(scoped owned item: Widget)\n"
    "  end Store;\n"
    "end Registry;\n";

// The same shape in A.7's LambdaParam (the slot that shares the machinery
// with the method slot — the reader is `Parser::parameterModifierRunLength`
// in src/parser/Parser.cpp). The pair's first word (`scoped`) sits at line 4,
// column 21 of that line.
const char* kLambdaRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): int\n"
    "    var g := lambda(scoped owned x: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end C;\n";

// The diagnostics the parameter lists must carry, byte for byte.
const char* kExpectedParam =
    "`scoped owned` is not a valid parameter modifier \xe2\x80\x94 `out owned` "
    "is the only modifier compound; the others are mutually exclusive "
    "(\xc2\xa7""22.3); keep one modifier";

const char* kExpectedLambda =
    "`scoped owned` is not a valid lambda parameter modifier \xe2\x80\x94 `out "
    "owned` is the only modifier compound; the others are mutually exclusive "
    "(\xc2\xa7""22.3); keep one modifier";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeAfterParamName = "expected ':' after parameter name";
const char* kCascadeCloseParamList = "expected ')' to close parameter list";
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

// §22.3 / A.4: the CONTEXTUAL `scoped` in front of another modifier word is
// ONE diagnostic, AT the pair's first word — pinned on the real AOT path
// (runAot).
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
//
// Pre-fix this program produced THREE errors: the first at the `owned` behind
// the pair ("expected ':' after parameter name" — the pair read as the name
// `scoped` with the modifier behind it left over), and two followed-ons
// cascaded behind it.
BEZEL_TEST(scoped_modifier_pair_10133,
           param_scoped_owned_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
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
        // The cascade is gone: none of the follow-on errors may appear.
        BEZEL_EXPECT_TRUE(blob.find(kCascadeAfterParamName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseParamList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// §22.3 / A.4: the same shape in A.7's LambdaParam is ONE diagnostic, AT the
// pair's first word — the two slots share the reader
// (`Parser::parameterModifierRunLength`, src/parser/Parser.cpp).
BEZEL_TEST(scoped_modifier_pair_10133,
           lambda_scoped_owned_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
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
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// The per-diagnostic oracle (the neighbouring #9994 / #10078 rows' style):
// the error COUNT, the exact TEXT, and the LOCATION — the pair's FIRST word.
//
// Pre-fix this program produced three errors, the first at line 6, column 30
// (the `owned` behind the pair); post-fix it produces one, at line 6,
// column 23 (the pair's first word).
BEZEL_TEST(scoped_modifier_pair_10133,
           param_scoped_owned_pair_is_located_at_the_first_word_spec_22_3) {
    auto r = parseAll(kParamRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedParam));
    // Line 6, column 23 — the `scoped` token, the pair's FIRST word. Pre-fix
    // the diagnostic pointed at line 6, column 30 (the `owned` behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{6});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{23});
}

// The per-diagnostic oracle for the LAMBDA PARAMETER slot.
BEZEL_TEST(scoped_modifier_pair_10133,
           lambda_scoped_owned_pair_is_located_at_the_first_word_spec_22_3) {
    auto r = parseAll(kLambdaRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedLambda));
    // Line 4, column 21 — the `scoped` token, the pair's FIRST word.
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{21});
}
