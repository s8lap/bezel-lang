// Spec-derived tests for fix #10527 — §7.9 / §15.1 / §17.11 / §22.7
// (v0.361): the OWNERSHIP pass's no-constructor screen must refuse an
// AUTO-PROPERTY of an inline-array type whose ELEMENT type is
// non-defaultable, exactly as it refuses the field twin.
//
// §7.9, verbatim (v0.361), *Default initialization*: "**Inline-array fields
// take this rule through their element type.** An inline-array field is
// defaultable exactly when its element type is (§17.11 — the owning forms
// included) … A field of `[N]T` at a non-defaultable element type (a
// non-nullable class type is the common case) … requires an explicit
// initializer or assignment in every constructor like any other
// non-defaultable field."
//
// §22.7, verbatim (v0.361): "Direct field assignments and reads, and
// **auto-property** assignments and reads (compiler-known storage, §23.1 —
// each is the backing field's assignment or read, and the assignment counts
// toward the gate), are not observations — they keep their existing
// definite-assignment rules (§28.8.1, constructors paragraph)." So an
// auto-property's backing storage IS a field.
//
// The screen under test is Ownership.cpp's `checkOwnedFieldDA`, reached
// through `isNonNullableReferenceAutoProp` — the ownership mirror of
// DefiniteAssignment.cpp's `isSevenNineStrictAutoProp`. It reports the
// "no constructor at all" case, which the definite-assignment pass's
// per-constructor walk never visits (a class with no ConstructorDecl is not
// walked there), so this is the only screen that catches the shape below.
//
// Before the fix, `isNonNullableReferenceAutoProp` had NO inline-array arm
// (its switch's `default:` arm answered "value/unknown" for
// `TypeRef::Kind::InlineArray`), so the shape compiled clean. Its field twin
// was refused by #10441's fix.
//
// Each row below is RED on the pre-fix base (it compiled) and GREEN with the
// fix. The admitting controls are spec-decided and green on the base, so they
// live in the conformance corpus, not here.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

bool diagContains(const bezel::test::JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

}  // namespace

// The no-constructor form of the issue's shape: a class whose auto-property
// is an inline array of a non-defaultable (class-typed) element, with NO
// constructor at all — so nothing assigns the backing storage and the
// synthesized default construction cannot satisfy §7.9. This is the screen
// `checkOwnedFieldDA` owns.
BEZEL_TEST(ownership_inline_array_nondefaultable_element_autoprop_10527,
           class_autoprop_inline_array_class_element_no_ctor_rejected_spec_7_9_15_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public class Box\n"
        "  public property P: [3]Cell;\n"
        "end Box;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var b := new Box();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "non-nullable field `P` needs an initializer or a constructor "
           "that assigns it"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The RECORD form of the same shape: a record's auto-property backing storage
// is the same storage shape a class field's is (§22.7).
BEZEL_TEST(ownership_inline_array_nondefaultable_element_autoprop_10527,
           record_autoprop_inline_array_class_element_no_ctor_rejected_spec_7_9_15_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public record Box\n"
        "  public property P: [3]Cell;\n"
        "end Box;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var b := new Box();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "non-nullable field `P` needs an initializer or a constructor "
           "that assigns it"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}
