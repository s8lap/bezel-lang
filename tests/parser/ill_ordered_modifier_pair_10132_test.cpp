// Regression tests for issue #10132 — an ILL-ORDERED modifier PAIR followed
// by a NAME in a FUNCTION TYPE's parameter list (`(ref owned x: int) -> void`)
// is read as the reserved word `owned` used as the NAME, so the name the
// author wrote is left over and the list CASCADES: eight diagnostics.
//
// §22.3 (v0.361): "The combination `out owned` is the only modifier compound;
// the others are mutually exclusive." A.5's
// `FuncParamMods ::= "ref" | "scoped" | "out" "owned"? | "owned"` (the set
// A.7's `LambdaParam ::= FuncParamMods? Identifier (":" Type)?` uses) admits
// ONE modifier.
//
// A.5's own rules differ from A.4's method slot: the name is OPTIONAL and may
// be a bare NamedType (A.5's `FuncParamType ::= FuncParamMods? (Identifier
// ":")? Type`), and the contextual `scoped` is the modifier when the next
// token can BEGIN a FuncParamType (an Identifier, `(` or `[`). So the test
// "a NAME follows the run" is this slot's: an IDENTIFIER behind the pair is
// the same mistake — it is either the name (`x: int`) or a NamedType
// (`Holder`) — while a bare type behind it (`int`) is not.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0), the issue's literal repro — the
// issue's own eight error lines, byte for byte:
//
//   ft:4:17: expected type name
//   ft:4:17: expected ')' to close function-type parameter list
//   ft:4:17: expected '->' after function-type parameter list
//   ft:4:21: expected ';' after local declaration
//   ft:4:21: expected expression
//   ft:4:26: expected ';' after expression statement
//   ft:4:26: expected expression
//   ft:4:28: expected expression
//
// Post-fix the pair is ONE diagnostic, AT the pair's FIRST word (`ref`, line
// 4, column 13 of the issue's repro).
//
// NOTE on the two programs below: the issue's literal repro spells the
// lambda `(a: int) => ()` — the RETIRED pre-v0.217 spelling — so that
// program draws that spelling's own warning beside the parameter's
// diagnostic. The rows therefore use the keyword-led `lambda(a: int) => ()`
// spelling for the "exactly one diagnostic" oracle, and pin the issue's
// literal repro as well.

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

// The issue's literal repro, verbatim: an ILL-ORDERED modifier pair followed
// by a NAME in A.5's FUNCTION-TYPE parameter list. The pair's first word
// (`ref`) sits at line 4, column 13 of that line.
const char* kFuncTypeRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): void\n"
    "    var g: (ref owned x: int) -> void := (a: int) => ();\n"
    "  end F;\n"
    "end C;\n";

// The same shape with the keyword-led lambda spelling, so that the program
// draws the parameter's diagnostic and nothing else.
const char* kFuncTypeKeywordLambdaRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): void\n"
    "    var g: (ref owned x: int) -> void := lambda(a: int) => ();\n"
    "  end F;\n"
    "end C;\n";

// The same shape with a bare NamedType behind the pair — A.5's name slot is
// OPTIONAL and may be a NamedType, so an Identifier behind the pair is the
// same mistake.
const char* kFuncTypeNamedTypeRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): void\n"
    "    var g: (ref owned Holder) -> void := lambda(a: int) => ();\n"
    "  end F;\n"
    "end C;\n";

// The diagnostic the function-type parameter list must carry, byte for byte:
// #10086's wording for a reserved-word pair (the contextual `scoped` pair
// quotes §22.3 in full instead — issue #10133's wording), with this slot's
// name.
const char* kExpected =
    "`ref owned` is not a valid function-type parameter modifier \xe2\x80\x94 "
    "`out owned` is the only modifier compound (\xc2\xa7""22.3); keep one "
    "modifier";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeTypeName = "expected type name";
const char* kCascadeCloseFuncList = "expected ')' to close function-type parameter list";
const char* kCascadeArrow = "expected '->' after function-type parameter list";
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
// window over the reject path itself.
constexpr int kIterations = 200;

}  // namespace

// §22.3 / A.5: an ILL-ORDERED modifier PAIR followed by a NAME in a FUNCTION
// TYPE's parameter list is ONE diagnostic, AT the pair's first word — pinned
// on the real AOT path (runAot).
//
// Pre-fix this program produced EIGHT errors: the first named the reserved
// word `owned` where the author wrote a modifier pair, and seven followed-ons
// cascaded behind it.
BEZEL_TEST(ill_ordered_modifier_pair_10132,
           func_type_ill_ordered_pair_is_one_diagnostic_at_the_first_word_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kFuncTypeKeywordLambdaRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        // The program was REJECTED, so it never ran: no stdout, no exit code.
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpected));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        // ONE diagnostic — the parameter's.
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
        BEZEL_EXPECT_TRUE(blob.find(kExpected) != std::string::npos);
        // The cascade is gone: none of the follow-on errors may appear.
        BEZEL_EXPECT_TRUE(blob.find(kCascadeTypeName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseFuncList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeArrow) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// The issue's LITERAL repro, verbatim: the same shape with the retired
// pre-v0.217 lambda spelling, which draws that spelling's own warning beside
// the parameter's diagnostic. The parameter's diagnostic is the first line,
// and the cascade behind it is gone.
BEZEL_TEST(ill_ordered_modifier_pair_10132,
           func_type_issue_repro_drops_the_cascade_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kFuncTypeRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpected));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        // TWO lines: the parameter's diagnostic and the retired lambda
        // spelling's own warning (an independent diagnostic of that program).
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{2});
        BEZEL_EXPECT_TRUE(blob.find(kExpected) != std::string::npos);
        // The cascade is gone.
        BEZEL_EXPECT_TRUE(blob.find(kCascadeTypeName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseFuncList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeArrow) == std::string::npos);
    }
}

// §22.3 / A.5: the same shape with a bare NamedType behind the pair — A.5's
// name slot is OPTIONAL and may be a NamedType, so an Identifier behind the
// pair is the same mistake.
BEZEL_TEST(ill_ordered_modifier_pair_10132,
           func_type_ill_ordered_pair_before_a_named_type_is_one_diagnostic_spec_22_3) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kFuncTypeNamedTypeRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpected));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
        BEZEL_EXPECT_TRUE(blob.find(kExpected) != std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeTypeName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseFuncList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeArrow) == std::string::npos);
    }
}

// The per-diagnostic oracle (the neighbouring #9994 / #10078 rows' style):
// the error COUNT, the exact TEXT, and the LOCATION — the pair's FIRST word.
//
// Pre-fix this program produced eight errors, the first at line 4, column 17
// (the reserved word behind the pair); post-fix it produces one, at line 4,
// column 13 (the pair's first word).
BEZEL_TEST(ill_ordered_modifier_pair_10132,
           func_type_ill_ordered_pair_is_located_at_the_first_word_spec_22_3) {
    auto r = parseAll(kFuncTypeKeywordLambdaRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpected));
    // Line 4, column 13 — the `ref` token, the pair's FIRST word. Pre-fix the
    // diagnostic pointed at line 4, column 17 (the `owned` behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{13});
}
