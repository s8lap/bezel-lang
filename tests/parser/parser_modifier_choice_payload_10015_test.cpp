// Regression tests for issue #10015 -- a parameter MODIFIER (`ref`, `out`,
// `out owned`, `scoped`) written in a CHOICE PAYLOAD slot is ONE diagnostic AT
// the modifier (Appendix A.3 CaseField admits only `owned`; v0.361).
// MEASURED pre-fix: `ref` -> ELEVEN diagnostics ("reserved word ... case
// payload field name" + cascade).
//
// A RUN of modifier words (`ref out body`) is the same mistake written twice:
// §22.3 admits ONE modifier in the slot (the `out owned` compound being the
// only two-word form), so the run is ONE diagnostic AT its first word, and
// the NAME behind the run still parses. MEASURED pre-fix: `ref out` ->
// THIRTEEN diagnostics ("reserved word ... case payload field name" + the
// cascade behind it).
#include <cstddef>
#include <cstdint>
#include <string>

#include "support/Diagnostic.hpp"
#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"
#include "support/parse_support.hpp"
#include "test_harness.hpp"

using bezel::test::parseAll;
using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {
const char* kSuffix = " takes no modifier (\xc2\xa7""22.3, Appendix A.3); drop it";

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

BEZEL_TEST(parser_modifier_choice_payload_10015,
           ref_in_a_choice_payload_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(ref body: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`ref` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

BEZEL_TEST(parser_modifier_choice_payload_10015,
           out_in_a_choice_payload_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(out body: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

BEZEL_TEST(parser_modifier_choice_payload_10015,
           out_owned_in_a_choice_payload_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(out owned body: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out owned` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

BEZEL_TEST(parser_modifier_choice_payload_10015,
           scoped_in_a_choice_payload_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(scoped body: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`scoped` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

// A RUN of modifier words (`ref out body`): §22.3 admits ONE modifier in a
// choice payload slot — the `out owned` compound is the only two-word form
// (§22.3: "The combination `out owned` is the only modifier compound; the
// others are mutually exclusive") — so a run is ONE mistake: ONE diagnostic
// AT the run's first word, naming the words the author wrote, and the NAME
// behind the run still parses as the payload field's name.
//
// MEASURED pre-fix: THIRTEEN diagnostics — "`ref` is a reserved word and
// cannot be a case payload field name" and the twelve behind it.
BEZEL_TEST(parser_modifier_choice_payload_10015,
           ref_out_run_in_a_choice_payload_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(ref out body: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`ref out` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

// The same run with the words in the other order (`out ref`): the diagnostic
// is AT the run's first word and names the run.
//
// MEASURED pre-fix: THIRTEEN diagnostics.
BEZEL_TEST(parser_modifier_choice_payload_10015,
           out_ref_run_in_a_choice_payload_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(out ref body: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out ref` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

// The same run on the real AOT path (runAot): the program is REJECTED, so it
// never ran — no stdout, no exit code — and the driver's stderr carries the
// ONE diagnostic.
//
// MEASURED pre-fix: the driver's stderr carried THIRTEEN lines.
BEZEL_TEST(parser_modifier_choice_payload_10015,
           ref_out_run_in_a_choice_payload_is_one_diagnostic_on_the_aot_path_spec_22_3) {
    auto r = runAot(
        "module M;\n\npublic choice F\n  A(ref out body: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`ref out` is a parameter modifier and a choice payload field"));
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(std::string("`ref out` is a parameter modifier and a choice payload field") + kSuffix) !=
                      std::string::npos);
    // The cause is the MODIFIER RUN, not a reserved word used as a name.
    BEZEL_EXPECT_TRUE(blob.find("reserved word") == std::string::npos);
    // None of the twelve follow-on errors may appear.
    BEZEL_EXPECT_TRUE(blob.find("expected case payload field name") == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find("expected ':' after case payload field name") == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find("expected type name") == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find("expected ')' to close choice case payload list") == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find("expected ';' after choice cases") == std::string::npos);
    BEZEL_EXPECT_TRUE(blob.find("expected member visibility") == std::string::npos);
}

// §22.3: `out owned` is the only modifier compound. The run detector must still
// read the two words as ONE modifier (a regression of the first fix collapsed
// this to ELEVEN lines because the compound test compared the wrong words).
BEZEL_TEST(parser_modifier_choice_payload_10015,
           out_owned_with_a_colon_in_a_choice_payload_keeps_the_compound_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(out owned: int),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{2});
    if (r.diagnostics.diagnostics().empty()) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out owned` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

// The compound is the modifier even when no name follows it (§22.3); FOUR lines, not NINE.
BEZEL_TEST(parser_modifier_choice_payload_10015,
           out_owned_without_a_name_in_a_choice_payload_keeps_the_compound_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic choice F\n  A(out owned),\n  B;\nend F;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{4});
    if (r.diagnostics.diagnostics().empty()) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out owned` is a parameter modifier and a choice payload field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{4});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{5});
    }
}

// The record positional slot shares the detector: `out owned: int` is TWO lines, not NINE.
BEZEL_TEST(parser_modifier_choice_payload_10015,
           out_owned_with_a_colon_in_a_record_slot_keeps_the_compound_spec_22_3) {
    auto r = parseAll(
        "module M;\n\npublic record R(out owned: int);\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{2});
    if (r.diagnostics.diagnostics().empty()) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out owned` is a parameter modifier and a positional field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{17});
    }
}
