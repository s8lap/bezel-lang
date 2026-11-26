// fix #9369 (spec §2.7 *Enclosing-type members* / §8.1 / §8.2 / §8.3 / §8.5,
// v0.359): the root `Object`'s INHERITED members are unreachable by BARE name
// in a class body.
//
// THE DEFECT. §8.1 declares the root `Object`:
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
// classes (including heap-array classes ...) directly through the inheritance
// chain". So `ToString`, `GetHashCode`, `Equals` and `GetType` are members of
// EVERY CLASS, INHERITED.
//
// §2.7's *Enclosing-type members* paragraph admits them to rule 1's bare-name
// lookup: "Inside a type's bodies, the enclosing type's accessible members
// (inherited included; instance and static, ...) participate in rule 1's
// bare-name lookup at a position fixed by the name's syntactic shape". §2.7's
// table gives the BARE CALLEE the same rank as a bare value read — "between
// local scope and module declarations" — so a bare `ToString()` in a class
// body is `this.ToString()`.
//
// MEASURED at the base (r30-c1 @ bc729a887): the issue's own program is
// REJECTED —
//
//     x_bare_tostring.bzl:2:32: unresolved identifier `ToString`
//
// The compiler has no synthesized `Object` TypeSymbol (§8.1: "`Object` is a
// compiler intrinsic; method bodies are provided by the runtime"; the root is
// modelled as the PRIMITIVE `PrimitiveType::Object`), so the root's members
// are in no class's member table nor in its `baseTypes` chain, and the
// enclosing-type lookup could not reach them.
//
// THE FIX. `SemaContext::rootObjectMethodSym` (src/sema/SemaContext.hpp)
// synthesizes the four universal INSTANCE members as real MethodSymbols, and
// `ExprTC::lookupName`'s enclosing-type arm consults them at the enclosing
// type's rank — so a class that DECLARES the member keeps its own (§12.2's
// hiding is not allowed), a base class's declaration wins over the root's, and
// a module-level declaration still ranks BELOW the enclosing type's member
// (§2.7's table).
//
// `ReferenceEquals` — the ONE static of §8.1's block — is NOT in this fix:
// §22.12 reaches a static member through the TYPE, and #9021 owns the bare
// spelling of it.
//
// ORACLE. `runAot` (the strict AOT path: fork-isolated `Driver::compileFile` +
// clang link + native exec), stdout pinned byte-for-byte after normalising the
// line ending. The rows below are RED on the base (every one of them either
// fails to compile there, or reports a different diagnostic).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// stdoutText is the program's raw captured stdout; the line ending is the
// platform's. Normalising "\r\n" to "\n" makes the pinned expectation
// platform-independent without weakening it — the whole output is compared,
// so a missing or extra line still fails the row.
std::string normalisedStdout(const JitResult& r) {
    std::string out = r.stdoutText;
    std::string out2;
    out2.reserve(out.size());
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] == '\r' && i + 1 < out.size() && out[i + 1] == '\n') continue;
        out2.push_back(out[i]);
    }
    return out2;
}

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO. A class whose method calls the root
// `Object`'s inherited `ToString` by BARE name.
//
// §8.5's default for a class is the runtime type's qualified name, so the
// answer is "M.K" — the module-qualified name of the class, exactly what the
// qualified spelling `k.ToString()` answers.
//
// FAILS-WITHOUT: the program is REJECTED — "unresolved identifier
//   `ToString`" — so it prints nothing at all.
// PASSES-WITH: "M.K".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_2_7_Object_inherited_ToString_is_reachable_by_bare_name) {
    auto r = runAot(
        "module M; class K "
        "  public method S(): string => ToString(); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    Console.WriteLine(k.S()); "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors() == false);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(normalisedStdout(r) == "M.K\n");
}

// ===========================================================================
// ROW 2 — THE OTHER TWO INHERITED MEMBERS, in one program, and the row READS
// THE DATA rather than pinning a constant: `Equals` is §8.3's reference
// equality for a class (an instance equals ITSELF and not another instance),
// and `GetHashCode` is §8.3's identity hash (the SAME object answers the same
// hash twice).
//
// The `Equals(other)` arm is the discriminating one: a lowering that ignored
// the argument (or boxed the receiver instead) would answer "True" for the
// other instance too.
//
// FAILS-WITHOUT: the program is REJECTED — "unresolved identifier `Equals`"
//   and "unresolved identifier `GetHashCode`" — so it prints nothing.
// PASSES-WITH: "True" / "False" / "True".
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_2_7_bare_Equals_and_GetHashCode_reach_the_root_Object_slot) {
    auto r = runAot(
        "module M; class K "
        "  public method SelfEq(): bool => Equals(this); "
        "  public method OtherEq(o: Object?): bool => Equals(o); "
        "  public method Hash(): int => GetHashCode(); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    var k2 := new K(); "
        "    Console.WriteLine(k.SelfEq().ToString()); "
        "    Console.WriteLine(k.OtherEq(k2).ToString()); "
        "    Console.WriteLine((k.Hash() = k.Hash()).ToString()); "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors() == false);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_TRUE(normalisedStdout(r) == "True\nFalse\nTrue\n");
}

// ===========================================================================
// ROW 3 — §8.2's `GetType` by bare name. The reflection itself is NOT
// IMPLEMENTED (§8.2 / #3819 / #4630), and the DEFERral is reported in sema
// so a chained use fires it unconditionally — the qualified spelling
// `k.GetType()` reports the very same diagnostic, and the bare spelling must
// not answer "unresolved identifier" instead.
//
// The row asserts the DIAGNOSTIC TEXT (a rejected program fills
// `JitResult::diagnostics`, so this is not a vacuous absence-assertion).
//
// FAILS-WITHOUT: the program is REJECTED with "unresolved identifier
//   `GetType`" — a different diagnostic.
// PASSES-WITH: the §8.2 reflection deferral, naming §8.2 and both trackers.
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_8_2_bare_GetType_reports_the_reflection_deferral) {
    auto r = runAot(
        "module M; class K "
        "  public method T(): Type => GetType(); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    Console.WriteLine(k.T().FullName); "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "reflection is not yet implemented"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "GetType()"));
    // The base's answer — the one this row replaces — must NOT be there any
    // more: the bare name now REACHES the member, so the refusal is §8.2's
    // and not §2.7's.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "unresolved identifier `GetType`"));
}

// ===========================================================================
// ROW 4 — §8.1's DECLARED FORMS are the arity the bare call is checked
// against: `GetType()` 0, `Equals(other: Object?)` 1, `GetHashCode()` 0,
// `ToString()` 0. The wording is the universal-arity diagnostic the QUALIFIED
// spelling already uses, so the two spellings answer one way.
//
// The row asserts the DIAGNOSTIC TEXT (the program is rejected, so the
// diagnostics are filled).
//
// FAILS-WITHOUT: the program is REJECTED with "unresolved identifier
//   `ToString`" / "`Equals`" — different diagnostics, and the arity is never
//   checked.
// PASSES-WITH: three universal-arity diagnostics, each naming §8.1.
// ===========================================================================
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_8_1_bare_universal_member_arity_is_the_declared_form) {
    auto r = runAot(
        "module M; class K "
        "  public method A(): string => ToString(1); "
        "  public method B(): bool => Equals(); "
        "  public method C(): bool => Equals(this, this); "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    Console.WriteLine(k.A()); "
        "    return 0; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the universal `Object.ToString` member takes 0 argument(s)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the universal `Object.Equals` member takes 1 argument(s)"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "unresolved identifier"));
}

// ===========================================================================
// ROWS 5-8 — §22.5's DEFAULT-VALUE POSITION.
//
// The rows above pin the bare-name SURFACE; these pin the §22.5 GATE on it.
// §22.5 (v0.360) — "A default-value expression may not: reference instance
// state (`this`, instance fields, instance properties) — the default belongs
// to the method's signature, not to a particular receiver's frame". §8.1 makes
// the root `Object`'s four universal members INHERITED INSTANCE members of
// every class, so a bare `ToString()` in a default-value expression is
// `this.ToString()` — the very reference §22.5 forbids, and exactly as a
// USER instance member's bare reference is.
//
// The user-member arm of `ExprTC::lookupName` records the hit in
// `defaultValueInstanceStateRef_` while `inDefaultValueExpr_` holds, and
// `ExprTC::runMethodBody` reports it after the default expression is
// visited. The root-`Object` arm did NOT record it, so the root's inherited
// members slipped past the gate the user's obey: a default that called one
// COMPILED (and the call's value silently vanished).
//
// The diagnostic asserted below is the ONE a USER instance member gets in the
// same position, so the root's inherited members answer exactly like a user's.
//
// ORACLE. `runAot` (the strict AOT path). Every row asserts the DIAGNOSTIC
// TEXT — the program is REJECTED, so the diagnostics are filled and the
// assertion is not a vacuous absence-check.
// ===========================================================================

// The §22.5 diagnostic for an instance member `name` referenced in a
// default-value expression:
// "a default-value expression may not reference instance state (`ToString` is
// an instance member) — the default belongs to the method's signature, not to
// a particular receiver's frame (§22.5)".
std::string expectDefaultValueRejects(const JitResult& r, const char* name) {
    // The program must be REJECTED, by the compiler, with a real source
    // location — not by a crash, a timeout or a sanitizer report.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    const std::string needle =
        std::string(
            "a default-value expression may not reference instance state (`") +
        name + "` is an instance member)";
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle.c_str()));
    // The citation §22.5 rides the same diagnostic line.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "(§22.5)"));
    // The base's answer — "unresolved identifier `ToString`", §2.7's — must
    // NOT be there any more: the bare name REACHES the member (§2.7 /
    // §8.1), so the refusal is §22.5's and not §2.7's.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "unresolved identifier"));
    return needle;
}

// ---------------------------------------------------------------------------
// ROW 5 — a METHOD parameter's default-value expression: the root's
// `ToString` (§8.1's `public virtual method ToString(): string;`).
//
// FAILS-WITHOUT: the program COMPILES — with only the `internal:` #3079
//   warning ("the argument of this `Console.WriteLine` failed to lower to a
//   value, so the whole statement emits nothing") — so the row's rejection
//   assertions fail.
// PASSES-WITH: "a default-value expression may not reference instance state
//   (`ToString` is an instance member) ... (§22.5)".
// ---------------------------------------------------------------------------
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_22_5_default_value_may_not_call_bare_ToString) {
    auto r = runAot(
        "module M; class K "
        "  public method M(s: string := ToString()): string => s; "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    Console.WriteLine(k.M()); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectDefaultValueRejects(r, "ToString");
}

// ---------------------------------------------------------------------------
// ROW 6 — the same position, the root's OTHER inherited instance member:
// `GetHashCode` (§8.1's `public virtual method GetHashCode(): int;`).
//
// FAILS-WITHOUT: the program COMPILES — with only the `internal:` #3079
//   warning.
// PASSES-WITH: "a default-value expression may not reference instance state
//   (`GetHashCode` is an instance member) ... (§22.5)".
// ---------------------------------------------------------------------------
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_22_5_default_value_may_not_call_bare_GetHashCode) {
    auto r = runAot(
        "module M; class K "
        "  public method M(h: int := GetHashCode()): int => h; "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    Console.WriteLine(k.M() - k.M()); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectDefaultValueRejects(r, "GetHashCode");
}

// ---------------------------------------------------------------------------
// ROW 7 — and the third: `Equals` (§8.1's `public virtual method
// Equals(other: Object?): bool;`). The argument is `null`, so the row is
// about the RECEIVER — the implicit `this` that §22.5 forbids — and not
// about the argument.
//
// FAILS-WITHOUT: the program COMPILES.
// PASSES-WITH: "a default-value expression may not reference instance state
//   (`Equals` is an instance member) ... (§22.5)".
// ---------------------------------------------------------------------------
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_22_5_default_value_may_not_call_bare_Equals) {
    auto r = runAot(
        "module M; class K "
        "  public method M(b: bool := Equals(null)): bool => b; "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    Console.WriteLine(k.M().ToString()); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectDefaultValueRejects(r, "Equals");
}

// ---------------------------------------------------------------------------
// ROW 8 — the CONSTRUCTOR parameter's default-value expression: the same
// §22.5 gate, at the position a constructor's parameter list sits in. A
// constructor's default is the called constructor's signature too, so §22.5
// governs it exactly as it governs a method's.
//
// FAILS-WITHOUT: the program COMPILES WITH NO DIAGNOSTIC AT ALL, runs, and
//   prints an empty line — the default's value silently vanished.
// PASSES-WITH: "a default-value expression may not reference instance state
//   (`ToString` is an instance member) ... (§22.5)".
// ---------------------------------------------------------------------------
BEZEL_TEST(object_inherited_bare_name_9369,
           spec_22_5_constructor_default_value_may_not_call_bare_ToString) {
    auto r = runAot(
        "module M; class K "
        "  public S: string; "
        "  public constructor(s: string := ToString()) "
        "    this.S := s; "
        "  end constructor; "
        "end K; "
        "class C "
        "  public static method Main(): int "
        "    var k := new K(); "
        "    Console.WriteLine(k.S); "
        "    return 0; "
        "  end Main; "
        "end C;");
    expectDefaultValueRejects(r, "ToString");
}
