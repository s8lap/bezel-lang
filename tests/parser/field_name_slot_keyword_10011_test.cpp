// Regression tests for issue #10011 — the #9983 FIELD-name arm over-fired: it
// reported "`K` is a reserved word and cannot be a field name" for ANY keyword
// in the field-name slot, including a keyword that is plainly NOT the intended
// name (a closing `end`, the next member's visibility / modifier, a second
// visibility word).
//
// §1.4 (v0.361): reserved words may not be used as identifiers. A.4:
// `FieldDecl ::= Visibility "static"? ("owned" | "scoped")? "readonly"?
// EqualityClause? Identifier ":" Type (":=" Expression)? ";"`. The reserved-
// word diagnostic is for a keyword that stands where the Identifier would and
// is followed by the ':' of the declaration; any other keyword keeps the
// generic "expected field name or member kind keyword" diagnostic.
//
// MEASURED on the base (r30-c1 = 76833b48a):
//   * `public` + `end C;`                 "`end` is a reserved word and cannot
//     be a field name" (the generic diagnostic before #9983).
//   * `public static` + `public x: int;` SIX diagnostics (the next member's
//     `public` swallowed as a "field name"); five without the arm.
//   * `protected internal _value: int;`   "`internal` is a reserved word …",
//     which is false: `internal` is a visibility, and the real defect is the
//     combined visibility (§13.5).

#include <cstddef>
#include <string>

#include "support/Diagnostic.hpp"
#include "support/parse_support.hpp"
#include "test_harness.hpp"

using bezel::test::parseAll;

namespace {

bool anyMentionsReservedWord(const bezel::DiagnosticEngine& d) {
    for (const auto& x : d.diagnostics()) {
        if (x.message.find("is a reserved word") != std::string::npos) return true;
    }
    return false;
}

const char* kGeneric = "expected field name or member kind keyword";

}  // namespace

BEZEL_TEST(field_name_slot_keyword_10011,
           dangling_visibility_then_end_is_not_a_reserved_field_name_spec_1_4) {
    auto r = parseAll(
        "module M;\n"
        "public class C\n"
        "  public\n"
        "end C;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{4});
    BEZEL_EXPECT_FALSE(anyMentionsReservedWord(r.diagnostics));
    if (r.diagnostics.diagnostics().empty()) return;
    BEZEL_EXPECT_EQ(r.diagnostics.diagnostics()[0].message, std::string(kGeneric));
    BEZEL_EXPECT_EQ(r.diagnostics.diagnostics()[0].location.line, 4u);
    BEZEL_EXPECT_EQ(r.diagnostics.diagnostics()[0].location.column, 1u);
}

BEZEL_TEST(field_name_slot_keyword_10011,
           dangling_static_does_not_swallow_next_visibility_spec_1_4) {
    auto r = parseAll(
        "module M;\n"
        "public class C\n"
        "  public static\n"
        "  public x: int;\n"
        "end C;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{5});
    BEZEL_EXPECT_FALSE(anyMentionsReservedWord(r.diagnostics));
    if (r.diagnostics.diagnostics().empty()) return;
    BEZEL_EXPECT_EQ(r.diagnostics.diagnostics()[0].message, std::string(kGeneric));
    BEZEL_EXPECT_EQ(r.diagnostics.diagnostics()[0].location.line, 4u);
    BEZEL_EXPECT_EQ(r.diagnostics.diagnostics()[0].location.column, 3u);
}

BEZEL_TEST(field_name_slot_keyword_10011,
           protected_internal_is_not_a_reserved_field_name_spec_1_4) {
    auto r = parseAll(
        "module M;\n"
        "public class C\n"
        "  protected internal _value: int;\n"
        "end C;\n");
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{5});
    BEZEL_EXPECT_FALSE(anyMentionsReservedWord(r.diagnostics));
    if (r.diagnostics.diagnostics().empty()) return;
    BEZEL_EXPECT_EQ(r.diagnostics.diagnostics()[0].message, std::string(kGeneric));
}
