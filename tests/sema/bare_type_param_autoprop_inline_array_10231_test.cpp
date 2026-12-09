// Spec-derived tests for fix #10231 — §7.10 / §7.9 (v0.361): §7.10's
// must-initialize rule reaches an AUTO-PROPERTY's backing storage and an
// INLINE ARRAY whose element is the declaration's own bare type parameter.
//
// §7.10, verbatim (v0.361): "A field or local of bare type `T` under an
// unconstrained parameter — or of any type the constraints in scope do not
// establish defaultable (§17.11; an inline array `[3]T` among them) — follows
// §7.9's non-nullable-reference rules (must-initialize, no vacuous `null`
// default), since T may be instantiated non-nullable or non-defaultable".
//
// §22.7 (v0.184): "auto-property assignments and reads … each is the backing
// field's assignment or read" — so an auto-property's backing storage IS a
// field, and §7.10's "a field" reaches it.
//
// Before the fix, `isSevenNineStrictAutoProp` (DefiniteAssignment.cpp) and
// `isNonNullableReferenceAutoProp` (Ownership.cpp) answered `false` for a
// type-parameter auto-property, and `isSevenNineStrictField` /
// `isNonNullableReferenceField` answered `false` for an inline-array field
// (the switch's `default:` arm covered `TypeRef::Kind::InlineArray` as
// "value/unknown"). So issue #10231's two repros compiled, and the storage
// was observed unset: repro 1 printed `count=0`, repro 2 read an empty Array.
//
// Each row below is RED on the pre-fix base (it compiled) and GREEN with the
// fix. The admitting controls (a `T?` auto-property, a `[3]T?` element array,
// a `[3]SomeClass` element array — the R-2 deferred row — and a
// `where T: value, new()` parameter) are spec-decided and green on the base,
// so they live in the conformance corpus, not here.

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

// Issue #10231's Repro 1, verbatim: a generic class whose AUTO-PROPERTY is
// typed by its own bare type parameter, with a constructor that assigns
// nothing. Pre-fix: compiled, and `b.P.Count` printed `count=0` (the backing
// storage observed unset).
BEZEL_TEST(sema_bare_type_param_autoprop_10231,
           class_autoprop_t_unassigned_rejected_spec_7_10_22_7) {
    auto r = runAot(
        "module M; "
        "public class Box<T> "
        "  public property P: T; "
        "  public constructor() end constructor; "
        "end Box; "
        "public class C "
        "  public static method Main() "
        "    var b := new Box<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.P.Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `P`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The no-constructor form of the same shape (Ownership.cpp's
// checkOwnedFieldDA screen).
BEZEL_TEST(sema_bare_type_param_autoprop_10231,
           class_autoprop_t_no_ctor_rejected_spec_7_9) {
    auto r = runAot(
        "module M; "
        "public class Box<T> "
        "  public property P: T; "
        "end Box; "
        "public class C "
        "  public static method Main() "
        "    var b := new Box<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.P.Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "non-nullable field `P` needs an initializer or a constructor "
           "that assigns it"));
}

// Issue #10231's Repro 2, verbatim: an INLINE ARRAY whose element is the
// declaration's own bare type parameter — the shape §7.10 names ("an inline
// array `[3]T` among them"). Pre-fix: compiled, and `b.v[0].Count` read an
// empty Array (a vacuous `null` default).
BEZEL_TEST(sema_bare_type_param_autoprop_10231,
           class_inline_array_t_unassigned_rejected_spec_7_10) {
    auto r = runAot(
        "module M; "
        "public class Box<T> "
        "  public v: [3]T; "
        "  public constructor() end constructor; "
        "end Box; "
        "public class C "
        "  public static method Main() "
        "    var b := new Box<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.v[0].Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `v`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The no-constructor form of the inline-array shape.
BEZEL_TEST(sema_bare_type_param_autoprop_10231,
           class_inline_array_t_no_ctor_rejected_spec_7_9) {
    auto r = runAot(
        "module M; "
        "public class Box<T> "
        "  public v: [3]T; "
        "end Box; "
        "public class C "
        "  public static method Main() "
        "    var b := new Box<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.v[0].Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "non-nullable field `v` needs an initializer or a constructor "
           "that assigns it"));
}

// The RECORD form of the inline-array shape: runRecordConstructor's screen
// (a record body field is the same storage shape a class field is — §7.9).
BEZEL_TEST(sema_bare_type_param_autoprop_10231,
           record_inline_array_t_unassigned_rejected_spec_7_9) {
    auto r = runAot(
        "module M; "
        "public record Box<T> "
        "  public v: [3]T; "
        "  public constructor() end constructor; "
        "end Box; "
        "public class C "
        "  public static method Main() "
        "    var b := new Box<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.v[0].Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `v`"));
}

// The RECORD form of the auto-property shape: a record's auto-property
// backing storage is the §7.9 obligation too (§22.7, §7.9).
BEZEL_TEST(sema_bare_type_param_autoprop_10231,
           record_autoprop_t_unassigned_rejected_spec_7_9_22_7) {
    auto r = runAot(
        "module M; "
        "public record Box<T> "
        "  public property P: T; "
        "  public constructor() end constructor; "
        "end Box; "
        "public class C "
        "  public static method Main() "
        "    var b := new Box<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.P.Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `P`"));
}
