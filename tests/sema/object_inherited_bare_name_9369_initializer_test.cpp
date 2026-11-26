// fix-forward #9369 (spec §22.8 / §8.1, v0.359): a field initializer may
// not reference the root `Object`'s INHERITED instance members.
//
// §22.8 (v0.360) — "Field initializers may not reference: `this`, instance
// members, `base`, virtual methods, or any expression that would observe
// `this` indirectly." §8.1 declares the root `Object`:
//
//     public class Object
//       public method GetType(): Type;
//       public virtual method Equals(other: Object?): bool;
//       public virtual method GetHashCode(): int;
//       public virtual method ToString(): string;
//       public static method ReferenceEquals(a: Object?, b: Object?): bool;
//     end Object;
//
// and adds: "`Object` is the universal root. Every type derives from it:
// classes ... directly through the inheritance chain". So `ToString`,
// `GetHashCode` and `Equals` are INHERITED INSTANCE members of every class —
// exactly as a USER base's instance method is, and exactly as §22.8 forbids in
// a field initializer.
//
// THE DEFECT THIS FIX-FORWARD CLOSES. The bare-name surface for the root's
// universal members (commit 415f887ff, the first half of #9369) synthesized
// them with a PARENT that is the root class symbol — and the root is a
// compiler intrinsic (§8.1: "`Object` is a compiler intrinsic; method bodies
// are provided by the runtime") modelled as the PRIMITIVE `Object`, so that
// parent is in no class's `baseTypes` chain. `ExprTC::checkNotInstanceMember`
// skips a member whose parent is neither the current type nor one of its
// ancestors, so the root's members SKIPPED the §22.8 check.
//
// MEASURED on 415f887ff (the tip this fix-forward sits on):
//
//   * an INSTANCE initializer `public property S: string := ToString();`
//     COMPILED, and the reviewer's probe `zz_init_uncontructed_dispatch.bzl`
//     then SEGV'd under ASan — "AddressSanitizer: SEGV on unknown address
//     0x000000000008 ... READ ... address points to the zero page" — because
//     the initializer called a VIRTUAL method on the half-built object;
//   * a STATIC initializer `public static readonly N: string := ToString();`
//     passed sema and died in codegen with "internal: lowerExpr returned null
//     for static field initializer — #1386" instead of a real diagnostic.
//
// THE FIX. `ExprTC::checkNotInstanceMember` now treats the root `Object`'s
// universal instance members as instance members of the current type, so BOTH
// positions are rejected with the SAME diagnostic a user instance member
// gets there.
//
// ORACLE. `runAot` (the strict AOT path: fork-isolated `Driver::compileFile` +
// clang link + native exec). Every row asserts the DIAGNOSTIC TEXT — the
// program is REJECTED, so the diagnostics are filled and the assertion is not
// a vacuous absence-check.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §22.8 diagnostic for the root `Object`'s universal member `name`:
// "a field initializer may not reference instance member `ToString` (§22.8)".
// The wording is the ONE a USER instance member gets in the same position
// (the lit track's `sema_field_init__instance_member_ref_diagnoses.bzl` pins
// it), so the root's inherited members answer exactly like a user's.
std::string expectInitializerRejects(const JitResult& r, const char* name) {
    // The program must be REJECTED, by the compiler, with a real source
    // location — not by a crash, a timeout or a sanitizer report.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    const std::string needle =
        std::string("a field initializer may not reference instance member `") +
        name + "`";
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle.c_str()));
    // The citation §22.8 rides the same diagnostic line.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "(§22.8)"));
    return needle;
}

}  // namespace

// ===========================================================================
// ROW 1 — the reviewer's `j_field_init.bzl` shape: an INSTANCE auto-property
// initializer that calls the root `Object`'s `ToString` by BARE name.
//
// §22.8: "Field initializers may not reference: `this`, instance members,
// `base`, virtual methods, or any expression that would observe `this`
// indirectly." `ToString` is a VIRTUAL method of the root, inherited by every
// class — and the object is not constructed while its initializer runs.
//
// FAILS-WITHOUT: the program COMPILES (415f887ff) — no diagnostic at all —
// so the row's rejection assertions fail.
// PASSES-WITH: "a field initializer may not reference instance member
//   `ToString` (§22.8)".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_initializer,
           spec_22_8_instance_initializer_may_not_call_bare_ToString) {
    auto r = runAot(
        "module M; class K "
        "  public property S: string := ToString(); "
        "  public method G(): string => S; "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    Console.WriteLine((new K()).G()); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectInitializerRejects(r, "ToString");
}

// ===========================================================================
// ROW 2 — the same position, the root's OTHER inherited instance member:
// `GetHashCode` (a VIRTUAL method, §8.1).
//
// FAILS-WITHOUT: the program COMPILES — no diagnostic.
// PASSES-WITH: "a field initializer may not reference instance member
//   `GetHashCode` (§22.8)".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_initializer,
           spec_22_8_instance_initializer_may_not_call_bare_GetHashCode) {
    auto r = runAot(
        "module M; class K "
        "  public property H: int := GetHashCode(); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    Console.WriteLine((new K()).H); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectInitializerRejects(r, "GetHashCode");
}

// ===========================================================================
// ROW 3 — and the third: `Equals` (a VIRTUAL method taking `other: Object?`,
// §8.1). The argument is `null`, so the row is about the RECEIVER — the
// implicit `this` that §22.8 forbids — and not about the argument.
//
// FAILS-WITHOUT: the program COMPILES — no diagnostic.
// PASSES-WITH: "a field initializer may not reference instance member
//   `Equals` (§22.8)".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_initializer,
           spec_22_8_instance_initializer_may_not_call_bare_Equals) {
    auto r = runAot(
        "module M; class K "
        "  public property E: bool := Equals(null); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    Console.WriteLine((new K()).E); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectInitializerRejects(r, "Equals");
}

// ===========================================================================
// ROW 4 — the STATIC position: a STATIC field initializer that calls the
// root `Object`'s `ToString` by bare name. A static initializer has no `this`
// at all, so the bare name cannot be resolved to an instance member — and the
// rejection must be §22.8's diagnostic, NOT the `internal:` #1386 codegen
// failure ("lowerExpr returned null for static field initializer") the
// unfixed compiler produced.
//
// FAILS-WITHOUT: the program COMPILES in sema and then fails in codegen with
//   the `internal:` #1386 message — so the §22.8 diagnostic is absent.
// PASSES-WITH: "a field initializer may not reference instance member
//   `ToString` (§22.8)".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_initializer,
           spec_22_8_static_initializer_may_not_call_bare_ToString) {
    auto r = runAot(
        "module M; class K "
        "  public static readonly S: string := ToString(); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    Console.WriteLine(K.S); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectInitializerRejects(r, "ToString");
}

// ===========================================================================
// ROW 5 — the STATIC auto-property position, the root's `GetHashCode`.
//
// FAILS-WITHOUT: the program COMPILES in sema and then fails in codegen with
//   "internal: lowerExpr returned null for static auto-property initializer
//   — #1386".
// PASSES-WITH: "a field initializer may not reference instance member
//   `GetHashCode` (§22.8)".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_initializer,
           spec_22_8_static_initializer_may_not_call_bare_GetHashCode) {
    auto r = runAot(
        "module M; class K "
        "  public static property H: int := GetHashCode(); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    Console.WriteLine(K.H); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectInitializerRejects(r, "GetHashCode");
}

// ===========================================================================
// ROW 6 — the STATIC auto-property position, the root's `Equals`.
//
// FAILS-WITHOUT: the program COMPILES in sema and then fails in codegen with
//   the `internal:` #1386 message.
// PASSES-WITH: "a field initializer may not reference instance member
//   `Equals` (§22.8)".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369_initializer,
           spec_22_8_static_initializer_may_not_call_bare_Equals) {
    auto r = runAot(
        "module M; class K "
        "  public static property E: bool := Equals(null); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    Console.WriteLine(K.E); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectInitializerRejects(r, "Equals");
}
