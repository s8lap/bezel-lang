// Regression tests for issue #10014 -- the CONTEXTUAL parameter modifier
// `scoped` written in a POSITIONAL-FIELD slot (Appendix A.3 ParamModifiers,
// B.2, v0.361) is ONE diagnostic AT the modifier, like #9993's `owned`/`ref`/
// `out`. MEASURED pre-fix: FIVE diagnostics, first at the field's name.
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

BEZEL_TEST(parser_modifier_scoped_10014,
           scoped_in_a_positional_field_is_one_diagnostic_at_the_modifier_spec_22_3) {
    auto r = parseAll(
        "module M;\n\nrecord R(scoped x: int);\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`scoped` is a parameter modifier and a positional field") + kSuffix);
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{10});
    }
}

