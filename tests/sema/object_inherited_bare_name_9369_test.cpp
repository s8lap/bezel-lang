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
