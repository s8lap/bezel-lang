// Regression tests for issue #10078 — a LAMBDA parameter written with TWO
// modifier words where the second is a reserved word used as the NAME
// (`lambda(ref owned: int)`, `lambda(out ref: int)`, `lambda(owned out: int)`)
// names the FIRST word as the reserved-word name and cascades 8-10
// diagnostics.
//
// §1.4 (v0.361): "Reserved words may not be used as identifiers, except for
// the contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `ref`, `out` and `owned`
// among the unconditionally reserved words, and A.7's name slot admits only
// an Identifier: `LambdaParam ::= FuncParamMods? Identifier (":" Type)?`.
//
// §22.3 (v0.361): "The combination `out owned` is the only modifier compound;
// the others are mutually exclusive." A.5's `FuncParamMods` (the set A.7's
// LambdaParam uses — "Same set as the method-declaration ParamModifiers
// (§A.4)") is `"ref" | "scoped" | "out" "owned"? | "owned"`, so `ref`, `out`
// and `owned` are modifier words and `ref owned` / `out ref` / `owned out` are
// NOT compounds.
//
// MEASURED pre-fix (r30-c1, bezelc 0.0.0): the lambda-parameter path judged
// a modifier word to be the NAME unless the next token could be one (an
// Identifier, the bare ignore `_`, or — for `out` — the keyword `owned`), so
// in `lambda(ref owned: int)` the `ref` was judged the name: the diagnostic
// named the WRONG word, and the eight follow-ons cascaded behind it.
//
//   lambda_ref_owned.bzl:4:21: `ref` is a reserved word and cannot be a
//                          lambda parameter name (§1.4, Appendix B.1); rename it
//   lambda_ref_owned.bzl:4:25: expected ')' to close lambda parameter list
//   lambda_ref_owned.bzl:4:25: expected '=>' in lambda expression
//   lambda_ref_owned.bzl:4:30: expected an identifier after the `owned`
//                          transfer marker — …
//   lambda_ref_owned.bzl:4:30: expected ';' after local declaration
//   lambda_ref_owned.bzl:4:30: expected expression
//   lambda_ref_owned.bzl:4:35: expected ';' after expression statement
//   lambda_ref_owned.bzl:4:35: expected expression
//   lambda_ref_owned.bzl:4:37: expected expression
//
// The METHOD-parameter path (A.4) gives ONE diagnostic, AT the second word,
// for the same shapes ("reserved keyword `owned` cannot be used as a parameter
// name"), so the two lists disagreed. Post-fix the lambda path agrees: ONE
// diagnostic, AT the word the author wrote as the name.
//
//   lambda_ref_owned.bzl:4:25: `owned` is a reserved word and cannot be a
//                          lambda parameter name (§1.4, Appendix B.1); rename it
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the SECOND word — the one in the name slot — not the modifier behind it),
// and the ABSENCE of the cascade text — the #9955 / #9971 / #9994 shape.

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

// The issue's literal repro, verbatim: a LAMBDA parameter written with two
// modifier words where the second is a reserved word used as the NAME. The
// word `owned` sits at line 4, column 25 of that line.
const char* kLambdaRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): int\n"
    "    var g := lambda(ref owned: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end C;\n";

// The issue's other two named shapes: `lambda(out ref: int)` (the `ref` at
// line 4, column 25) and `lambda(owned out: int)` (the `out` at line 4,
// column 27).
const char* kLambdaOutRefRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): int\n"
    "    var g := lambda(out ref: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end C;\n";

const char* kLambdaOwnedOutRepro =
    "module M;\n"
    "class C\n"
    "  public method F(): int\n"
    "    var g := lambda(owned out: int) => 1;\n"
    "    return 1;\n"
    "  end F;\n"
    "end C;\n";

// The diagnostics the lambda parameters must carry, byte for byte.
const char* kExpectedOwned =
    "`owned` is a reserved word and cannot be a lambda parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedRef =
    "`ref` is a reserved word and cannot be a lambda parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedOut =
    "`out` is a reserved word and cannot be a lambda parameter name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadeLambdaParamName = "expected lambda parameter name";
const char* kCascadeCloseList = "expected ')' to close lambda parameter list";
const char* kCascadeArrow = "expected '=>' in lambda expression";
const char* kCascadeTransferMarker =
    "expected an identifier after the `owned` transfer marker";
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
// reports the name slot 200 times over.
constexpr int kIterations = 200;

}  // namespace

// §1.4 / Appendix B.1 / A.7 / §22.3: a LAMBDA parameter written with two
// modifier words, the second a reserved word used as the NAME, is ONE
// diagnostic, AT that second word — pinned on the real AOT path (runAot).
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
//
// Pre-fix this program produced NINE errors: the first named the WRONG word
// (the modifier `ref`, at column 21) and the eight follow-ons cascaded behind
// it. Post-fix it produces one, naming the word in the NAME slot (column 25).
BEZEL_TEST(reserved_word_lambda_modifier_pair_10078,
           lambda_two_modifier_words_are_one_diagnostic_at_the_second_word_spec_1_4) {
    for (int i = 0; i < kIterations; ++i) {
        auto r = runAot(kLambdaRepro);
        BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
        // The program was REJECTED, so it never ran: no stdout, no exit code.
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOwned));
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        if (r.diagnostics.diagnostics().size() != 1) return;

        const std::string blob = r.diagnostics.diagnostics()[0].message;
        // ONE diagnostic — the lambda parameter's.
        BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
        BEZEL_EXPECT_TRUE(blob.find(kExpectedOwned) != std::string::npos);
        // The cascade is gone: none of the follow-on errors may appear.
        BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaParamName) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeCloseList) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeArrow) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeTransferMarker) == std::string::npos);
        BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
    }
}

// The per-diagnostic oracle (the neighbouring #9971 / #9994 rows' style): the
// error COUNT, the exact TEXT, and the LOCATION — the word in the NAME slot.
//
// Pre-fix this program produced nine errors, the first at line 4, column 21
// (the MODIFIER `ref`); post-fix it produces one, at line 4, column 25 (the
// `owned` the author wrote as the name).
BEZEL_TEST(reserved_word_lambda_modifier_pair_10078,
           lambda_two_modifier_words_are_located_at_the_second_word_spec_1_4) {
    auto r = parseAll(kLambdaRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedOwned));
    // Line 4, column 25 — the `owned` token. Pre-fix the diagnostic pointed at
    // line 4, column 21 (the `ref` modifier behind it).
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{25});
}

// §22.3 (v0.361): `out ref` is not a modifier compound ("the combination `out
// owned` is the only modifier compound; the others are mutually exclusive"),
// so the `ref` is the reserved word the author wrote as the NAME.
//
// Pre-fix this program produced TEN errors, the first naming the `out`
// modifier; post-fix it produces one, at the `ref` (line 4, column 25).
BEZEL_TEST(reserved_word_lambda_modifier_pair_10078,
           lambda_out_ref_is_one_diagnostic_at_the_ref_spec_1_4) {
    auto r = runAot(kLambdaOutRefRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedRef));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedRef) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaParamName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}

// §22.3 (v0.361): `owned out` is not a modifier compound either, so the `out`
// is the reserved word the author wrote as the NAME.
//
// Pre-fix this program produced TEN errors, the first naming the `owned`
// modifier; post-fix it produces one, at the `out` (line 4, column 27).
BEZEL_TEST(reserved_word_lambda_modifier_pair_10078,
           lambda_owned_out_is_one_diagnostic_at_the_out_spec_1_4) {
    auto r = runAot(kLambdaOwnedOutRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOut));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOut) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeLambdaParamName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeExpression) == std::string::npos);
}
