// fix #9488 (spec §22.5 *Permitted default-value expressions* / §8.1 / §12.3,
// v0.360): a default-value expression may not reference `this` — the
// `this.`-qualified spelling skipped the §22.5 gate, and the value silently
// vanished.
//
// THE RULE. §22.5 (v0.360), *Permitted default-value expressions*, says a
// default-value expression "may not: reference instance state (`this`,
// instance fields, instance properties) — the default belongs to the method's
// signature, not to a particular receiver's frame". The permitted list is
// "be a literal, constant, or `default(T)`; call static methods ...; read other
// static state ...; read other parameters appearing earlier in the same
// parameter list" — an INSTANCE member is in none of them.
//
// THE DEFECT. The gate is driven by a SIDE CHANNEL: `ExprTC::lookupName`
// records the bare name it resolved in `defaultValueInstanceStateRef_`, and
// `ExprTC::runMethodBody` reports it after the default expression is visited.
// A `this.`-qualified read resolves through the MEMBER-ACCESS path and never
// reaches that arm, so it recorded NOTHING.
//
// The consequence was not a missing diagnostic but a MISCOMPILE. MEASURED on
// the base (r30-c1 @ 924881b01), the issue's own program COMPILES — with only
// the `internal:` #3079 warning ("the argument of this `Console.WriteLine`
// failed to lower to a value, so the whole statement emits nothing") — and
// PRINTS NOTHING: the default `this.X` read the receiver's field at a point
// where no receiver is bound, and the read degraded to "no value" instead of
// being a compile error.
//
// THE BARE-NAME SPELLING OF THE SAME READ IS ALREADY REJECTED, with §22.5's
// own diagnostic — so the `this.` spelling was the hole:
//
//     a default-value expression may not reference instance state
//     (`I` is an instance member) — the default belongs to the method's
//     signature, not to a particular receiver's frame (§22.5)
//
// THE FIX. `ExprTC::checkDefaultValueThisRef` (src/sema/ExprTypecheck_Exprs.cpp)
// writes the SAME channel the bare-name arm writes, so the two spellings
// answer with the ONE §22.5 diagnostic, at the default expression's own
// position. The member kind is decided by the SAME two lookups the bare-name
// arm uses (the enclosing type's member, walking the base types, and the root
// `Object`'s universal members), so the two spellings cannot drift apart; a
// STATIC member is left alone, because §22.5 explicitly permits a default to
// "read other static state".
//
// ORACLE. `runAot` (the strict AOT path: fork-isolated `Driver::compileFile` +
// clang link + native exec). Every row asserts the DIAGNOSTIC TEXT AND ITS
// POSITION: the program is REJECTED, so the diagnostics are filled and the
// assertion is not a vacuous absence-check. A rejected program never runs, so
// there is no stdout to pin and no allocation to leak — the leak oracle has
// nothing to measure on a program the compiler refuses.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §22.5 diagnostic for an instance member `name` referenced in a
// default-value expression:
//
//   "a default-value expression may not reference instance state (`X` is an
//   instance member) — the default belongs to the method's signature, not to
//   a particular receiver's frame (§22.5)"
//
// `line`/`col` are the default expression's OWN position — the position the
// BARE-NAME spelling reports at, so the two spellings are pinned to the same
// place.
void expectDefaultValueRejects(const JitResult& r, const char* name,
                               int line, int col) {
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
    // The POSITION: the default expression's own line and column — the same
    // place the bare-name spelling reports at.
    const std::string where = ":" + std::to_string(line) + ":" +
                              std::to_string(col) + ": ";
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, where.c_str()));
    // The base's answer — the #3079 "failed to lower to a value" warning and
    // a program that ran and printed nothing — must NOT be there any more:
    // §22.5 refuses the program before it is lowered.
    BEZEL_EXPECT_FALSE(
        diagnosticMessageContains(r, "failed to lower to a value"));
    // A rejected program never executes: nothing was printed.
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
}

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO, verbatim. A method parameter's default-value
// expression reading an instance FIELD (`this.X`) and an instance METHOD
// (`this.I()`) through the explicit `this.` spelling.
//
// MEASURED on the base (r30-c1 @ 924881b01): the program COMPILES with only
//   the `internal:` #3079 warning and PRINTS NOTHING — the default's value
//   silently vanished.
// PASSES-WITH: two §22.5 diagnostics, at the two defaults' own positions.
// ===========================================================================
BEZEL_TEST(default_value_this_instance_state_9488,
           spec_22_5_default_value_may_not_reference_this_field_and_method) {
    auto r = runAot(
        "module M;\n"
        "class K\n"
        "  public X: int := 7;\n"
        "  public method I(): string => \"i\";\n"
        "  public method M(a: int := this.X, b: string := this.I()): string => b;\n"
        "end K;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var k := new K();\n"
        "    Console.WriteLine(k.M());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectDefaultValueRejects(r, "X", 5, 29);
    expectDefaultValueRejects(r, "I", 5, 50);
}

// ===========================================================================
// ROW 2 — an instance PROPERTY through the `this.` spelling. §22.5 names
// "instance fields, instance properties" together, so the property spelling
// must answer exactly like the field spelling.
//
// MEASURED on the base: the program COMPILES and PRINTS NOTHING.
// PASSES-WITH: the §22.5 diagnostic naming `P`.
// ===========================================================================
BEZEL_TEST(default_value_this_instance_state_9488,
           spec_22_5_default_value_may_not_reference_this_property) {
    auto r = runAot(
        "module M;\n"
        "class K\n"
        "  public P: int := 3;\n"
        "  public method M(a: int := this.P): int => a;\n"
        "end K;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectDefaultValueRejects(r, "P", 4, 29);
}

// ===========================================================================
// ROW 3 — the root `Object`'s INHERITED instance member, through the `this.`
// spelling.
//
// §8.1 declares the root `Object` with "public virtual method ToString():
// string;" and adds "`Object` is the universal root. Every type derives from
// it", so `ToString` is an INHERITED INSTANCE member of every class. The
// BARE spelling of it is already refused by §22.5 (the neighbouring suite
// `object_inherited_bare_name_9369` pins that), and the `this.` spelling must
// answer identically.
//
// MEASURED on the base: the program COMPILES and PRINTS NOTHING.
// PASSES-WITH: the §22.5 diagnostic naming `ToString`.
// ===========================================================================
BEZEL_TEST(default_value_this_instance_state_9488,
           spec_22_5_default_value_may_not_reference_this_root_Object_member) {
    auto r = runAot(
        "module M;\n"
        "class K\n"
        "  public method M(a: string := this.ToString()): string => a;\n"
        "end K;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectDefaultValueRejects(r, "ToString", 3, 32);
}

// ===========================================================================
// ROW 4 — `this` ITSELF, with no member after it. §22.5 names `this` FIRST
// in its list ("reference instance state (`this`, instance fields, instance
// properties)"), so the receiver on its own is the forbidden reference.
//
// MEASURED on the base: the program COMPILES and PRINTS NOTHING.
// PASSES-WITH: the §22.5 diagnostic naming `this`.
// ===========================================================================
BEZEL_TEST(default_value_this_instance_state_9488,
           spec_22_5_default_value_may_not_reference_this_itself) {
    auto r = runAot(
        "module M;\n"
        "class K\n"
        "  public method M(a: K := this): int => 1;\n"
        "end K;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectDefaultValueRejects(r, "this", 3, 27);
}

// ===========================================================================
// ROW 5 — the instance field read inside a LARGER default expression
// (`this.X + 1`): the §22.5 gate reads the default EXPRESSION, not the
// default's outermost shape, so a read nested in an operator is the same
// violation.
//
// MEASURED on the base: the program COMPILES and PRINTS NOTHING.
// PASSES-WITH: the §22.5 diagnostic naming `X`.
// ===========================================================================
BEZEL_TEST(default_value_this_instance_state_9488,
           spec_22_5_default_value_may_not_reference_this_in_arithmetic) {
    auto r = runAot(
        "module M;\n"
        "class K\n"
        "  public X: int := 7;\n"
        "  public method M(a: int := this.X + 1): int => a;\n"
        "end K;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectDefaultValueRejects(r, "X", 4, 29);
}

// ===========================================================================
// ROW 6 — the CONSTRUCTOR's parameter default: the same §22.5 gate, at the
// position a constructor's parameter list sits in. A constructor's default is
// the called constructor's signature too, so §22.5 governs it exactly as it
// governs a method's.
//
// MEASURED on the base: the program COMPILES and PRINTS NOTHING.
// PASSES-WITH: the §22.5 diagnostic naming `X`.
// ===========================================================================
BEZEL_TEST(default_value_this_instance_state_9488,
           spec_22_5_constructor_default_value_may_not_reference_this_field) {
    auto r = runAot(
        "module M;\n"
        "class K\n"
        "  public X: int := 3;\n"
        "  public constructor(a: int := this.X)\n"
        "    this.X := a;\n"
        "  end constructor;\n"
        "end K;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectDefaultValueRejects(r, "X", 4, 32);
}

// ===========================================================================
// ROW 7 — the `base.` spelling of the same read. §12.3 makes `base.X` the
// base class's member, which is an instance member like any other; the
// default is the CALLER's frame, where no receiver — base or derived — is
// bound.
//
// MEASURED on the base: the program COMPILES and prints 0 — the WRONG value
//   (the field's own value is 3): the read degraded to "no value" where no
//   receiver is bound, and the zero-init filled the slot.
// PASSES-WITH: the §22.5 diagnostic naming `X`.
// ===========================================================================
BEZEL_TEST(default_value_this_instance_state_9488,
           spec_22_5_default_value_may_not_reference_base_field) {
    auto r = runAot(
        "module M;\n"
        "class B\n"
        "  public X: int := 3;\n"
        "end B;\n"
        "class K: B\n"
        "  public constructor(a: int := base.X)\n"
        "    this.X := a;\n"
        "  end constructor;\n"
        "end K;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n");
    expectDefaultValueRejects(r, "X", 6, 32);
}
