// Spec-derived tests for fix #10441 — §7.9 / §15.1 / §17.11 (v0.361):
// an INLINE-ARRAY field whose ELEMENT type is non-defaultable is §7.9-strict
// storage — the constructor must initialize it.
//
// §7.9, verbatim (v0.361): "**Inline-array fields take this rule through
// their element type.** An inline-array field is defaultable exactly when its
// element type is (§17.11 — the owning forms included): a field of type
// `[N]T?`, `[N owned]T?`, or `[N]T` at a defaultable `T` satisfies the
// must-initialize rule vacuously and is implicitly initialized per slot —
// all-`null` at a nullable element type, the element's zero value otherwise —
// so no constructor need assign it. A field of `[N]T` at a non-defaultable
// element type (a non-nullable class type is the common case), and `[N owned]T`
// in every form, requires an explicit initializer or assignment in every
// constructor like any other non-defaultable field."
//
// §15.1, verbatim (v0.361): "When the element type is not defaultable — a
// non-nullable class type is the common case — the array has no default slots
// and is initialized explicitly under §7.9's rules: a local before its first
// use, at its declaration or by a later assignment of the whole array, and a
// field by a field initializer or an assignment in every constructor."
//
// §15.1.1, verbatim (v0.361), on the owning form's own example: "Non-null
// owned slots; no default slots, so initialized explicitly (§7.9)".
//
// Before the fix, `isSevenNineStrictField` (DefiniteAssignment.cpp) and
// `isNonNullableReferenceField` (Ownership.cpp) classified an inline-array
// field as a VALUE type (the switch's `default:` arm covered
// `TypeRef::Kind::InlineArray` as "value/unknown"), so `public v: [3]Cell;`
// compiled with no initializer and no assigning constructor — the three
// element slots had no default, and the first read of `b.v[0]` read an unset
// reference. Its non-array twin `public v: Cell;` was refused all along.
//
// Each row below is RED on the pre-fix base (it compiled) and GREEN with the
// fix. The admitting controls — a `[3]Cell?` element array, a `[3]int`
// element array, an array initialized by an initializer, an array assigned
// whole in every constructor, an array assigned through `this(...)` chaining,
// and the owning form's nullable-element spelling — are spec-decided and
// green on the base, so they live in the conformance corpus, not here.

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

// Issue #10441's repro, verbatim: a class whose inline-array field has a
// non-defaultable (class-typed) element, with a constructor that assigns
// nothing. Pre-fix: compiled clean, and the three element slots had no
// default — the first read of `b.v[0]` read an unset reference.
BEZEL_TEST(sema_inline_array_nondefaultable_element_10441,
           class_inline_array_class_element_unassigned_rejected_spec_7_9_15_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public class Box\n"
        "  public v: [3]Cell;\n"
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
        r, "constructor does not initialize non-nullable field `v`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The same shape with NO constructor at all — Ownership.cpp's
// `checkOwnedFieldDA` screen (a class the definite-assignment pass never
// visits: it has no ConstructorDecl to walk).
BEZEL_TEST(sema_inline_array_nondefaultable_element_10441,
           class_inline_array_class_element_no_ctor_rejected_spec_7_9_15_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public class Box\n"
        "  public v: [3]Cell;\n"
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
        r, "non-nullable field `v` needs an initializer or a constructor "
           "that assigns it"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The OWNING form (§15.1.1): `[N owned]T` has a non-nullable class element,
// so its slots have no default either — "Non-null owned slots; no default
// slots, so initialized explicitly (§7.9)".
BEZEL_TEST(sema_inline_array_nondefaultable_element_10441,
           class_owning_inline_array_class_element_unassigned_rejected_spec_7_9_15_1_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public class Box\n"
        "  public v: [2 owned]Cell;\n"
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
        r, "constructor does not initialize non-nullable field `v`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The RECORD form: a record body field is the same storage shape a class
// field is (§7.9), so `runRecordConstructor`'s per-constructor screen closes
// the same obligation.
BEZEL_TEST(sema_inline_array_nondefaultable_element_10441,
           record_inline_array_class_element_unassigned_rejected_spec_7_9_15_1) {
    auto r = runAot(
        "module M;\n"
        "public class Cell public tag: int := 3; end Cell;\n"
        "public record Box\n"
        "  public v: [3]Cell;\n"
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
        r, "constructor does not initialize non-nullable field `v`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}
