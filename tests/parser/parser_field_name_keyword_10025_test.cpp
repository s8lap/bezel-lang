// Regression tests for issue #10025 -- a reserved word in a FIELD name slot
// NOT followed by ':' keeps #9983's ONE diagnostic AT the word (A.4 FieldDecl,
// B.1; v0.361), without the false claim on #10011's shapes. MEASURED pre-fix:
// generic "expected field name or member kind keyword" + 2-6 cascade lines.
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

BEZEL_TEST(parser_field_name_keyword_10025,
           reserved_word_field_name_assign_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = parseAll(
        "module M;\npublic class C\n  public out := 1;\nend C;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out` is a reserved word and cannot be a field name (\xc2\xa7""1.4, Appendix B.1); rename it"));
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{10});
    }
}

BEZEL_TEST(parser_field_name_keyword_10025,
           reserved_word_field_name_no_colon_type_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = parseAll(
        "module M;\npublic class C\n  public out int;\nend C;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out` is a reserved word and cannot be a field name (\xc2\xa7""1.4, Appendix B.1); rename it"));
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{10});
    }
}

BEZEL_TEST(parser_field_name_keyword_10025,
           reserved_word_field_name_call_shape_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = parseAll(
        "module M;\npublic class C\n  public out(x: int);\nend C;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out` is a reserved word and cannot be a field name (\xc2\xa7""1.4, Appendix B.1); rename it"));
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{10});
    }
}

BEZEL_TEST(parser_field_name_keyword_10025,
           reserved_word_field_name_generic_shape_is_one_diagnostic_at_the_word_spec_1_4) {
    auto r = parseAll(
        "module M;\npublic class C\n  public out<T>: int;\nend C;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;
    {
        const auto& d = r.diagnostics.diagnostics()[0];
        BEZEL_EXPECT_EQ(d.message, std::string("`out` is a reserved word and cannot be a field name (\xc2\xa7""1.4, Appendix B.1); rename it"));
        BEZEL_EXPECT_EQ(d.location.line, std::uint32_t{3});
        BEZEL_EXPECT_EQ(d.location.column, std::uint32_t{10});
    }
}

