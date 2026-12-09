// Spec-derived tests for fix #10182 — §7.10 / §7.9 (v0.361): §7.9's
// must-initialize rule reaches a field whose declared type is the
// declaration's OWN bare type parameter.
//
// §7.10, verbatim (v0.361): "A field or local of bare type `T` under an
// unconstrained parameter — or of any type the constraints in scope do not
// establish defaultable (§17.11; an inline array `[3]T` among them) — follows
// §7.9's non-nullable-reference rules (must-initialize, no vacuous `null`
// default), since T may be instantiated non-nullable or non-defaultable".
//
// §7.9, verbatim: "Every non-nullable field must be either: assigned a value
// in every constructor before the constructor returns, or given a field
// initializer at its declaration."
//
// Before the fix, `isSevenNineStrictField` (DefiniteAssignment.cpp) and its
// ownership-pass mirror `isNonNullableReferenceField` (Ownership.cpp, the
// class no-constructor screen) answered `false` for every type-parameter
// field, so `record R<T> { public v: T; public constructor() ... }` compiled
// and `new R<Array<int>>().v.Count` silently read 0 (issue #10182's q8
// repro), while the non-generic twin `public v: Array<int>;` was refused.
//
// Each row below is RED on the pre-fix base (it compiled) and GREEN with the
// fix. The admitting controls (`where T: value, new()` — §14.2's "the
// constraints that together establish defaultable (§17.11)" — a `T?` field,
// a constructor that assigns `T`) are spec-decided and green on the base, so
// they live in the conformance corpus, not here.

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

// Issue #10182's q8 repro, verbatim: a BODY record under an unconstrained
// `T`, with an explicit constructor that assigns nothing. Pre-fix: compiled,
// printed `count=0` (the field observed unset).
BEZEL_TEST(sema_bare_type_param_field_10182,
           record_explicit_ctor_unassigned_t_field_rejected_spec_7_10) {
    auto r = runAot(
        "module M; "
        "public record R<T> "
        "  public v: T; "
        "  public constructor() end constructor; "
        "end R; "
        "public class C "
        "  public static method Main() "
        "    var r := new R<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + r.v.Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `v`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§7.9"));
}

// The no-constructor record form (issue #10182, "the same deferral reaches
// the no-constructor form"): checkRecordNoCtorFieldCompletion's screen.
BEZEL_TEST(sema_bare_type_param_field_10182,
           record_no_ctor_t_field_rejected_spec_7_10) {
    auto r = runAot(
        "module M; "
        "public record R<T> "
        "  public v: T; "
        "end R; "
        "public class C "
        "  public static method Main() "
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "non-nullable field `v` needs an initializer or a constructor "
           "that assigns it"));
}

// The CLASS form with an explicit constructor (runConstructor's screen).
BEZEL_TEST(sema_bare_type_param_field_10182,
           class_explicit_ctor_unassigned_t_field_rejected_spec_7_10) {
    auto r = runAot(
        "module M; "
        "public class B<T> "
        "  public v: T; "
        "  public constructor() end constructor; "
        "end B; "
        "public class C "
        "  public static method Main() "
        "    var b := new B<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.v.Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `v`"));
}

// The CLASS no-constructor form (Ownership.cpp's checkOwnedFieldDA screen).
BEZEL_TEST(sema_bare_type_param_field_10182,
           class_no_ctor_t_field_rejected_spec_7_10) {
    auto r = runAot(
        "module M; "
        "public class B<T> "
        "  public v: T; "
        "end B; "
        "public class C "
        "  public static method Main() "
        "    var b := new B<Array<int>>(); "
        "    Console.WriteLine(\"count=\" + b.v.Count.ToString()); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "non-nullable field `v` needs an initializer or a constructor "
           "that assigns it"));
}

// #8132's shape: a class field under `where T: class` — §7.10's "of any type
// the constraints in scope do not establish defaultable": `class` restricts T
// to non-nullable reference types, none of which is defaultable (§17.11).
BEZEL_TEST(sema_bare_type_param_field_10182,
           class_constraint_t_field_unassigned_rejected_spec_7_10_issue_8132) {
    auto r = runAot(
        "module M; "
        "public class B<T> where T: class "
        "  public v: T; "
        "  public constructor() end constructor; "
        "end B; "
        "public class C "
        "  public static method Main() "
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `v`"));
}

// `where T: value` ALONE does not establish defaultable: it admits a choice,
// and no choice is defaultable (§17.11). §14.2 names `value, new()` as "the
// constraints that together establish defaultable". A plausible wrong fix
// (exempting any `value`-constrained parameter) leaves this row red.
BEZEL_TEST(sema_bare_type_param_field_10182,
           value_only_constraint_t_field_unassigned_rejected_spec_7_10) {
    auto r = runAot(
        "module M; "
        "public record R<T> where T: value "
        "  public v: T; "
        "  public constructor() end constructor; "
        "end R; "
        "public class C "
        "  public static method Main() "
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(
        r, "constructor does not initialize non-nullable field `v`"));
}
