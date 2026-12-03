// Regression tests for issue #9993 — a parameter MODIFIER (`owned` / `ref` /
// `out`) written in a POSITIONAL-FIELD slot must yield ONE diagnostic, AT
// the modifier, naming the rule — NOT the "reserved word" wording — with no
// cascade.
//
// §22.3 (v0.361) lists `ref`, `out`, `out owned` and `owned` as the PARAMETER
// modifiers, and Appendix A.3's `PositionalField ::= Identifier ":" Type`
// admits no modifier at all: §28.1's list of the positions `owned` may appear
// in does not include a record's positional field (§9.7 — a record carries no
// disposal obligation, so it can hold no owned field), and `ref` / `out` are
// §22.3's parameter modifiers, which a field is not. So the word the author
// wrote in that slot is the modifier they tried to write, not the name they
// meant — and the diagnostic must say so.
//
// MEASURED pre-fix (r30-c1 + #9971, bezelc r43-c81a9e5f-28-g97eb5a003):
//
//   * `record Session(owned Log: Object);` — SIX diagnostics: "`owned` is a
//     reserved word and cannot be a positional field name (§1.4, Appendix
//     B.1); rename it" at 3:16 (the wrong CAUSE — the author did not mean to
//     name a field `owned`; the remedy "rename it" is advice they cannot
//     follow), then "expected ':' after positional field name" (3:22),
//     "expected ')' to close positional / primary-ctor list" (3:25), two
//     "expected member visibility …" (3:33, 3:34) and "expected 'end'" (4:1).
//   * `record Session(ref Log: Object);` and `record Session(out Log:
//     Object);` — the same six-line shape, with `ref` / `out` in place of
//     `owned`.
//   * `record Session(out owned Log: Object);` — TEN diagnostics.
//
// The rows below pin the diagnostic COUNT, the exact TEXT, the LOCATION (the
// modifier the author wrote, not the ':' behind it) and the ABSENCE of both
// the cascade text and the "reserved word" wording.
//
// The #9971 rows (tests/parser/reserved_word_name_slot_9971_test.cpp) still
// pin the OTHER half of the rule: a reserved word used as the field's NAME
// (`record R(out: int);`) keeps the #9971 message, byte for byte. This file
// does not re-pin that shape — a row green on both arms pins nothing.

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

// The issue's repro, verbatim: the word `owned` sits at line 3, column 16 of
// that line.
const char* kOwnedModifierRepro =
    "module M;\n"
    "\n"
    "record Session(owned Log: Object);\n";

// The other two parameter modifiers in the same slot (the issue names them
// beside `owned`): `ref` at line 2, column 10 and `out` at line 3, column 10.
const char* kRefAndOutModifierRepro =
    "module M;\n"
    "record A(ref Log: Object);\n"
    "record B(out Log: Object);\n";

// §22.3's only modifier compound (`out owned`), in the same slot: the two
// words sit at line 3, column 16.
const char* kOutOwnedCompoundRepro =
    "module M;\n"
    "\n"
    "record Session(out owned Log: Object);\n";

// The diagnostics the declarations must carry, byte for byte.
const char* kExpectedOwnedModifier =
    "`owned` is a parameter modifier and a positional field takes no "
    "modifier (\xc2\xa7""22.3, Appendix A.3); drop it";

const char* kExpectedRefModifier =
    "`ref` is a parameter modifier and a positional field takes no "
    "modifier (\xc2\xa7""22.3, Appendix A.3); drop it";

const char* kExpectedOutModifier =
    "`out` is a parameter modifier and a positional field takes no "
    "modifier (\xc2\xa7""22.3, Appendix A.3); drop it";

const char* kExpectedOutOwnedModifier =
    "`out owned` is a parameter modifier and a positional field takes no "
    "modifier (\xc2\xa7""22.3, Appendix A.3); drop it";

// The wording the fix REMOVES: the author wrote a modifier, not a name, so
// "reserved word" is the wrong cause and "rename it" is advice they cannot
// follow.
const char* kWrongCauseReservedWord = "reserved word";

// The cascade text the base produced behind the real diagnostic.
const char* kCascadePositionalFieldName = "expected positional field name";
const char* kCascadeColon = "expected ':' after positional field name";
const char* kCascadeTypeName = "expected type name";
const char* kCascadeCloser =
    "expected ')' to close positional / primary-ctor list";
const char* kCascadeMemberVisibility = "expected member visibility";
const char* kCascadeEnd = "expected 'end'";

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

// §22.3 / Appendix A.3: a parameter MODIFIER in a POSITIONAL-FIELD slot is
// ONE diagnostic, AT the modifier, naming the rule — pinned on the real AOT
// path (runAot).
//
// runAot reports a compile REJECT as one Error whose message is the captured
// driver stderr, so the blob carries the diagnostics verbatim.
//
// Pre-fix this program produced SIX errors, the first of them the #9971
// "reserved word" message at the modifier (the wrong cause) and five
// follow-ons; post-fix it produces one.
BEZEL_TEST(positional_field_modifier_9993,
           owned_modifier_in_a_positional_field_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = runAot(kOwnedModifierRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOwnedModifier));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOwnedModifier) != std::string::npos);
    // The cause is the MODIFIER, not a reserved word used as a name.
    BEZEL_EXPECT_TRUE(blob.find(kWrongCauseReservedWord) == std::string::npos);
    // None of the five follow-on errors may appear.
    BEZEL_EXPECT_TRUE(blob.find(kCascadePositionalFieldName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeTypeName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeCloser) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeMemberVisibility) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeEnd) == std::string::npos);
}

// The per-diagnostic oracle (the #9971 rows' style): the error COUNT, the
// exact TEXT, and the LOCATION — the modifier the author wrote.
//
// Pre-fix this program produced six errors, the first at line 3, column 16
// (the modifier, but with the wrong cause) and the rest follow-ons; post-fix
// it produces one, naming the rule.
BEZEL_TEST(positional_field_modifier_9993,
           owned_modifier_in_a_positional_field_is_located_at_the_modifier_spec_22_3) {
    auto r = parseAll(kOwnedModifierRepro);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(kExpectedOwnedModifier));
    BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
    BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{16});
}

// The other two parameter modifiers §22.3 lists (`ref` and `out`), in the same
// slot: ONE diagnostic each, AT the modifier, no cascade.
//
// Pre-fix each of the two fields produced a six-line cascade behind the
// #9971 "reserved word" message; post-fix each is one diagnostic.
BEZEL_TEST(positional_field_modifier_9993,
           ref_and_out_modifiers_in_a_positional_field_are_one_diagnostic_each_spec_22_3) {
    auto r = runAot(kRefAndOutModifierRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedRefModifier));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    // TWO diagnostics — one per field.
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{2});
    BEZEL_EXPECT_TRUE(blob.find(kExpectedRefModifier) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kExpectedOutModifier) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kWrongCauseReservedWord) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadePositionalFieldName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeTypeName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeCloser) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeMemberVisibility) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeEnd) == std::string::npos);
}

// §22.3's only modifier COMPOUND (`out owned`) in the same slot: ONE
// diagnostic, AT the compound, naming both words.
//
// Pre-fix this program produced TEN diagnostics; post-fix it produces one.
BEZEL_TEST(positional_field_modifier_9993,
           out_owned_compound_in_a_positional_field_is_one_diagnostic_spec_22_3) {
    auto r = runAot(kOutOwnedCompoundRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, kExpectedOutOwnedModifier));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(
        blob.find(kExpectedOutOwnedModifier) != std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kWrongCauseReservedWord) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadePositionalFieldName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeColon) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeTypeName) == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find(kCascadeCloser) == std::string::npos);
}
