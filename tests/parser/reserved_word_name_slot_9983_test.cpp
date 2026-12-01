// Regression tests for issue #9983 — a RESERVED WORD used as a FIELD,
// PROPERTY, ENUM CONSTANT, TYPE, LOCAL CONST or CHOICE CASE name (and as a
// CASE PAYLOAD FIELD name) must yield ONE diagnostic, AT the word, with no
// cascade. Plus the #2090 local-variable slot, whose declaration diagnostic
// was already right but whose name was NOT remembered — so a use of the name
// in the body cascaded.
//
// §1.4 (v0.361): "Reserved words may not be used as identifiers, except for
// the contextual keywords listed in Appendix B which have meaning only in
// specific syntactic positions." Appendix B.1 lists `out`, `ref` and `owned`
// among the unconditionally reserved words, and every one of these slots
// admits only an Identifier in the name slot: A.4's
// `FieldDecl ::= Visibility … Identifier ":" Type …` and
// `PropertyDecl ::= … Identifier ":" Type …`, A.3's
// `EnumConstant ::= Identifier`, A.3's
// `ChoiceCase ::= Identifier CasePayload? SerializedClause?` and
// `CaseField ::= "owned"? Identifier ":" Type …`, A.2/A.4's type declarations'
// name slot, and A.6's
// `LocalConstDecl ::= "const" Identifier (":" Type)? ":=" ConstExpr ";"`.
//
// MEASURED pre-fix (bezelc 0.0.0, base r30-c1 / r44-m13-9971):
//
//   * `public out: int;`                    FOUR diagnostics, the first
//     "expected field name or member kind keyword" — none of them names the
//     reserved word.
//   * the class property (accessor block)   the same shape, first "expected
//     property name or '[' for indexer".
//   * `property out: int;` (interface)      the same shape.
//   * `out;` (enum body)                    SEVEN, first "expected enum
//     constant name (enum body requires at least one)".
//   * `A, out;` (enum body)                 FOUR, first "expected enum
//     constant name after ','".
//   * `public class out … end out;`         FIVE, first "expected type name".
//   * `const out: int := 0;`                the same shape, first "expected
//     name in local const declaration".
//   * `out;` (choice body)                  SEVEN, first "expected choice case
//     name (choice body requires at least one)".
//   * `Other(out: int);` (choice body)      the same, first "expected case
//     payload field name".
//   * `var out: int := 0; return out;`      the declaration's diagnostic was
//     already right ("`out` is a reserved keyword and cannot be used as an
//     identifier (Appendix B.1); rename it") but the USE cascaded behind it —
//     FOUR follow-on errors.
//
// The rows below pin the diagnostic TEXT, the COUNT of errors, the LOCATION
// (the word the author wrote, not the ':' behind it), and the ABSENCE of the
// cascade text.

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

#include "support/Diagnostic.hpp"     // DiagnosticEngine — the rows' oracle
#include "support/aot_support.hpp"    // runAot — the real bezelc AOT oracle
#include "support/parse_support.hpp"  // parseAll — the per-diagnostic oracle
#include "test_harness.hpp"

using bezel::test::parseAll;
using bezel::test::runAot;

namespace {

// ---------------------------------------------------------------------------
// The programs — the issue's repros, one per name slot.
// ---------------------------------------------------------------------------

// A.4 FieldDecl.
const char* kFieldProgram =
    "module M;\n"
    "public class C\n"
    "  public out: int;\n"
    "end C;\n";

// A.4 PropertyDecl (a class property, with an accessor block).
const char* kPropertyProgram =
    "module M;\n"
    "public class C\n"
    "  public property out: int\n"
    "    get => 0;\n"
    "  end out;\n"
    "end C;\n";

// A.4 IfaceProperty (the interface member's own property slot).
const char* kIfacePropertyProgram =
    "module M;\n"
    "public interface I\n"
    "  property out: int;\n"
    "end I;\n";

// A.3 EnumConstant — the first constant of the body.
const char* kEnumProgram =
    "module M;\n"
    "public enum E\n"
    "  out;\n"
    "end E;\n";

// A.3 EnumConstant — a constant after a ','.
const char* kEnumAfterCommaProgram =
    "module M;\n"
    "public enum E\n"
    "  A, out;\n"
    "end E;\n";

// A.2/A.4 — the type declaration's own name slot.
const char* kTypeProgram =
    "module M;\n"
    "public class out\n"
    "end out;\n";

// A.6 LocalConstDecl.
const char* kLocalConstProgram =
    "module M;\n"
    "public class C\n"
    "  public method F(): int\n"
    "    const out: int := 0;\n"
    "    return 0;\n"
    "  end F;\n"
    "end C;\n";

// A.3 ChoiceCase.
const char* kChoiceCaseProgram =
    "module M;\n"
    "public choice C\n"
    "  out;\n"
    "end C;\n";

// A.3 CaseField — a case payload field.
const char* kCasePayloadProgram =
    "module M;\n"
    "public choice C\n"
    "  Other(out: int);\n"
    "end C;\n";

// A.6 LocalDecl — the #2090 slot, with a USE of the name in the body.
const char* kLocalVarUseProgram =
    "module M;\n"
    "public class C\n"
    "  public method F(): int\n"
    "    var out: int := 0;\n"
    "    return out;\n"
    "  end F;\n"
    "end C;\n";

// ---------------------------------------------------------------------------
// The diagnostics — byte for byte.
// ---------------------------------------------------------------------------

const char* kExpectedField =
    "`out` is a reserved word and cannot be a field name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedProperty =
    "`out` is a reserved word and cannot be a property name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedEnumConstant =
    "`out` is a reserved word and cannot be an enum constant name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedTypeName =
    "`out` is a reserved word and cannot be a type name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedLocalConst =
    "`out` is a reserved word and cannot be a local const name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedChoiceCase =
    "`out` is a reserved word and cannot be a choice case name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

const char* kExpectedCasePayloadField =
    "`out` is a reserved word and cannot be a case payload field name "
    "(\xc2\xa7""1.4, Appendix B.1); rename it";

// The #2090 local-VARIABLE slot keeps its own diagnostic text (the closed
// #2090 pins it for every reserved keyword) — what was missing there was the
// "remember the name" recovery, so a USE of the name resolves.
const char* kExpectedLocalVar =
    "`out` is a reserved keyword and cannot be used as an identifier "
    "(Appendix B.1); rename it";

// ---------------------------------------------------------------------------
// The shared oracles.
// ---------------------------------------------------------------------------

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

// The AOT oracle: the program is REJECTED, the captured driver stderr carries
// EXACTLY ONE diagnostic line, it names the reserved word and the slot, and
// it carries NONE of the cascade text the base produced behind it.
void expectAotOneDiagnostic(const char* program, const char* expected,
                            std::initializer_list<const char*> cascade) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // The program was REJECTED, so it never ran: no stdout, no exit code.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    if (r.diagnostics.diagnostics().size() != 1) return;

    const std::string blob = r.diagnostics.diagnostics()[0].message;
    BEZEL_EXPECT_EQ(countDiagnosticLines(blob), std::size_t{1});
    BEZEL_EXPECT_TRUE(blob.find(expected) != std::string::npos);
    for (const char* needle : cascade) {
        BEZEL_EXPECT_TRUE(blob.find(needle) == std::string::npos);
    }
}

// The per-diagnostic oracle: the error COUNT, the exact TEXT, and the
// LOCATION — the word the author wrote.
void expectDiagnosticAtWord(const char* program, const char* expected,
                             std::uint32_t line, std::uint32_t column) {
    auto r = parseAll(program);
    BEZEL_EXPECT_EQ(r.diagnostics.errorCount(), std::size_t{1});
    if (r.diagnostics.diagnostics().size() != 1) return;

    const auto& d = r.diagnostics.diagnostics()[0];
    BEZEL_EXPECT_EQ(d.message, std::string(expected));
    BEZEL_EXPECT_EQ(d.location.line, line);
    BEZEL_EXPECT_EQ(d.location.column, column);
}

}  // namespace

// ---------------------------------------------------------------------------
// A.4 FieldDecl.
// ---------------------------------------------------------------------------

// Pre-fix this program produced FOUR diagnostics (the generic "expected field
// name or member kind keyword" plus three "expected member visibility …"
// behind it); post-fix it produces one, at the word.
BEZEL_TEST(reserved_word_name_slot_9983,
           field_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(
        kFieldProgram, kExpectedField,
        {"expected field name or member kind keyword",
         "expected member visibility (public, private, internal, or protected)"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           field_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kFieldProgram, kExpectedField, 3, 10);
}

// ---------------------------------------------------------------------------
// A.4 PropertyDecl.
// ---------------------------------------------------------------------------

BEZEL_TEST(reserved_word_name_slot_9983,
           property_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(
        kPropertyProgram, kExpectedProperty,
        {"expected property name or '[' for indexer",
         "expected ':' after property name"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           property_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kPropertyProgram, kExpectedProperty, 3, 19);
}

// ---------------------------------------------------------------------------
// A.4 IfaceProperty — the interface member's own property slot.
// ---------------------------------------------------------------------------

BEZEL_TEST(reserved_word_name_slot_9983,
           interface_property_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(
        kIfacePropertyProgram, kExpectedProperty,
        {"expected property name or '[' for indexer",
         "expected ':' after interface property name"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           interface_property_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kIfacePropertyProgram, kExpectedProperty, 3, 12);
}

// ---------------------------------------------------------------------------
// A.3 EnumConstant.
// ---------------------------------------------------------------------------

BEZEL_TEST(reserved_word_name_slot_9983,
           enum_constant_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(
        kEnumProgram, kExpectedEnumConstant,
        {"expected enum constant name",
         "expected ';' after enum constants"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           enum_constant_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kEnumProgram, kExpectedEnumConstant, 3, 3);
}

BEZEL_TEST(reserved_word_name_slot_9983,
           enum_constant_after_comma_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(
        kEnumAfterCommaProgram, kExpectedEnumConstant,
        {"expected enum constant name after ','",
         "expected ';' after enum constants"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           enum_constant_after_comma_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kEnumAfterCommaProgram, kExpectedEnumConstant, 3, 6);
}

// ---------------------------------------------------------------------------
// A.2/A.4 — the type declaration's name slot.
// ---------------------------------------------------------------------------

BEZEL_TEST(reserved_word_name_slot_9983,
           type_name_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(kTypeProgram, kExpectedTypeName,
                           {"expected type name"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           type_name_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kTypeProgram, kExpectedTypeName, 2, 14);
}

// ---------------------------------------------------------------------------
// A.6 LocalConstDecl.
// ---------------------------------------------------------------------------

BEZEL_TEST(reserved_word_name_slot_9983,
           local_const_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(kLocalConstProgram, kExpectedLocalConst,
                           {"expected name in local const declaration",
                            "expected expression"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           local_const_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kLocalConstProgram, kExpectedLocalConst, 4, 11);
}

// ---------------------------------------------------------------------------
// A.3 ChoiceCase.
// ---------------------------------------------------------------------------

BEZEL_TEST(reserved_word_name_slot_9983,
           choice_case_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(
        kChoiceCaseProgram, kExpectedChoiceCase,
        {"expected choice case name",
         "expected member visibility (public, private, internal, or protected)"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           choice_case_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kChoiceCaseProgram, kExpectedChoiceCase, 3, 3);
}

// ---------------------------------------------------------------------------
// A.3 CaseField — the case payload field.
// ---------------------------------------------------------------------------

BEZEL_TEST(reserved_word_name_slot_9983,
           case_payload_field_reserved_word_is_one_diagnostic_at_the_word_spec_1_4) {
    expectAotOneDiagnostic(
        kCasePayloadProgram, kExpectedCasePayloadField,
        {"expected case payload field name",
         "expected ':' after case payload field name",
         "expected ')' to close choice case payload list"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           case_payload_field_reserved_word_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kCasePayloadProgram, kExpectedCasePayloadField, 3, 9);
}

// ---------------------------------------------------------------------------
// A.6 LocalDecl — the #2090 slot's "remember the name" recovery.
// ---------------------------------------------------------------------------

// Pre-fix this program produced FIVE diagnostics (the #2090 declaration
// diagnostic plus FOUR behind the USE of the name); post-fix it produces one:
// the declaration's own, and the use reads the name it introduced.
BEZEL_TEST(reserved_word_name_slot_9983,
           local_variable_use_of_a_reserved_word_name_resolves_spec_1_4) {
    expectAotOneDiagnostic(kLocalVarUseProgram, kExpectedLocalVar,
                           {"expected expression",
                            "expected ';' after return statement"});
}

BEZEL_TEST(reserved_word_name_slot_9983,
           local_variable_use_of_a_reserved_word_name_is_located_at_the_word_spec_1_4) {
    expectDiagnosticAtWord(kLocalVarUseProgram, kExpectedLocalVar, 4, 9);
}
