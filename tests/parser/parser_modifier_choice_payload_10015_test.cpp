// Regression tests for issue #10015 -- a parameter MODIFIER (`ref`, `out`,
// `out owned`, `scoped`) written in a CHOICE PAYLOAD slot is ONE diagnostic AT
// the modifier (Appendix A.3 CaseField admits only `owned`; v0.361).
// MEASURED pre-fix: `ref` -> ELEVEN diagnostics ("reserved word ... case
// payload field name" + cascade).
#include <cstddef>
#include <cstdint>
#include <string>

#include "support/Diagnostic.hpp"
#include "support/parse_support.hpp"
#include "test_harness.hpp"

using bezel::test::parseAll;

namespace {
const char* kSuffix = " takes no modifier (\xc2\xa7""22.3, Appendix A.3); drop it";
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

