// Spec-derived tests for fix #10527 — §7.9 / §15.1 / §17.11 / §22.7
// (v0.361): an AUTO-PROPERTY of an inline-array type whose ELEMENT type is
// non-defaultable is §7.9-strict backing storage — the constructor must
// initialize it, exactly like the field twin.
//
// §7.9, verbatim (v0.361), *Default initialization*: "**Inline-array fields
// take this rule through their element type.** An inline-array field is
// defaultable exactly when its element type is (§17.11 — the owning forms
// included): a field of type `[N]T?`, `[N owned]T?`, or `[N]T` at a
// defaultable `T` satisfies the must-initialize rule vacuously and is
// implicitly initialized per slot — all-`null` at a nullable element type,
// the element's zero value otherwise — so no constructor need assign it. A
// field of `[N]T` at a non-defaultable element type (a non-nullable class
// type is the common case), and `[N owned]T` in every form, requires an
// explicit initializer or assignment in every constructor like any other
// non-defaultable field."
//
// §15.1, verbatim (v0.361): "When the element type is not defaultable — a
// non-nullable class type is the common case — the array has no default slots
// and is initialized explicitly under §7.9's rules: a local before its first
// use, at its declaration or by a later assignment of the whole array, and a
// field by a field initializer or an assignment in every constructor."
//
// §22.7, verbatim (v0.361): "Direct field assignments and reads, and
// **auto-property** assignments and reads (compiler-known storage, §23.1 —
// each is the backing field's assignment or read, and the assignment counts
// toward the gate), are not observations — they keep their existing
// definite-assignment rules (§28.8.1, constructors paragraph)." So an
// auto-property's backing storage IS a field, and §7.9's must-initialize rule
// reaches it.
//
// §7.10, verbatim (v0.361): "A field or local of bare type `T` under an
// unconstrained parameter — or of any type the constraints in scope do not
// establish defaultable (§17.11; an inline array `[3]T` among them) — follows
// §7.9's non-nullable-reference rules (must-initialize, no vacuous `null`
// default), since T may be instantiated non-nullable or non-defaultable."
//
// Before the fix, `isSevenNineStrictAutoProp` (DefiniteAssignment.cpp) and
// `isNonNullableReferenceAutoProp` (Ownership.cpp) had NO inline-array arm
// at all — their switches' `default:` arm answered "value/unknown" for
// `TypeRef::Kind::InlineArray` — so `public property P: [3]Cell;` compiled
// with no initializer and no assigning constructor, and the three element
// slots had no default: the first read of `b.P[0]` read an unset reference.
// Its field twin `public v: [3]Cell;` was refused by #10441's fix, and its
// non-array auto-property twin `public property P: Cell;` was refused all
// along.
//
// Each row below is RED on the pre-fix base (it compiled) and GREEN with the
// fix. The admitting controls — a `[3]Cell?` element array, a `[3]int`
// element array, an auto-property with an initializer, an auto-property
// assigned whole in every constructor, an auto-property assigned through a
// `this(...)` chain, a record's defaultable-element auto-property, and a
// `[3]T` auto-property whose `T` the constraints establish defaultable — are
// spec-decided and green on the base, so they live in the conformance corpus,
// not here.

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

// Issue #10527's repro, verbatim: a class whose AUTO-PROPERTY has an
// inline-array type of a non-defaultable (class-typed) element, with a
// constructor that assigns nothing. Pre-fix: compiled clean, and the three
// element slots had no default — the first read of `b.P[0]` read an unset
// reference.
BEZEL_TEST(sema_inline_array_nondefaultable_element_autoprop_10527,
           class_autoprop_inline_array_class_element_unassigned_rejected_spec_7_9_15_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public class Box\n"
        "  public property P: [3]Cell;\n"
        "  public constructor() end constructor;\n"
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
        r, "constructor does not initialize non-nullable field `P`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The RECORD form: a record's auto-property backing storage is the same
// storage shape a class field's is (§22.7), so §7.9's rule reaches it the
// same way.
BEZEL_TEST(sema_inline_array_nondefaultable_element_autoprop_10527,
           record_autoprop_inline_array_class_element_unassigned_rejected_spec_7_9_15_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public record Box\n"
        "  public property P: [3]Cell;\n"
        "  public constructor() end constructor;\n"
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
        r, "constructor does not initialize non-nullable field `P`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The BARE-TYPE-PARAMETER element (§7.10, §22.7): `[3]T` at the
// declaration's own unconstrained type parameter. The element is a
// non-nullable reference with no default value, so §7.9's must-initialize
// rule reaches the auto-property's backing storage exactly as it reaches the
// field twin — the same rule #10231 landed for the FIELD pair's inline-array
// arm, and the same rule this fix mirrors into the AUTO-PROPERTY pair.
BEZEL_TEST(sema_inline_array_nondefaultable_element_autoprop_10527,
           class_autoprop_inline_array_bare_type_param_unassigned_rejected_spec_7_10_22_7) {
    auto r = runAot(
        "module M;\n"
        "public class Box<T>\n"
        "  public property P: [3]T;\n"
        "  public constructor() end constructor;\n"
        "end Box;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var b := new Box<Array<int>>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `P`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}
