// Regression test for #10105 — an IMPORTED generic type's own `where` clause
// is not enforced at the importer's instantiation site.
//
// Spec §14.2 (v0.363), *A type parameter as the type argument* case 1:
//
//   "The argument is a type parameter `P` — a field `C<W>` in `class Box<W>`,
//    a call `G<U>(…)` at written or inferred type arguments in the body of
//    `F<U>`: the constraint is decided at that site, by `P`'s own constraints.
//    `P` satisfies the constraint exactly when its constraints guarantee it at
//    every substitution they admit, as a matter of language rule …"
//
// and the §14.2 bounds table's rows for `notnull`, `class`, `value` and
// `new()`.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// `Resolver::checkGenericConstraints` (src/sema/TypeResolution_Checks.cpp) runs
// at EVERY instantiation site. For a naming whose ARGUMENT is a type parameter
// in scope, the §14.2 case-1 GUARANTEE question is asked in
// `Resolver::recordDeferredNested` — which reads the inner type's constraint
// items off the DECLARING NODE's `where` clauses
// (`innerDecl.genericConstraints`).
//
// `ModuleLoader` never assigns `Symbol::decl` for an imported type (the
// importing compilation has no AST for a dependency's types at all), so for an
// imported `tsym` that declaring node does not exist and the question was
// NEVER ASKED at the importer. MEASURED on `r30-c1` with a real two-module
// build (`bezelc -c lib.bzl -o lib.o`, then `bezelc --import lib.o app.bzl`):
//
//   imported `public class C<T> where T: notnull` (and the same with `value`,
//   with `class`, with `new()`)
//     + importer `public class W<B> { private _c: C<B>? := null; }`
//       → ADMITTED, no diagnostic at any severity;
//   the SAME declarations in ONE module
//       → REFUSED: "type argument `B` does not satisfy the constraint
//         `where T: notnull` of `C` (§14.2): the parameter `B` carries no
//         constraint that guarantees it at every substitution its constraints
//         admit; add a constraint on `B` that guarantees it (§14.2 "A type
//         parameter as the type argument")".
//
// The module boundary was the whole difference. The DATA was not missing: the
// inner parameter's constraints ride the wire
// (`ModuleMetadataBuilder::convertGenericParams` exports them as
// `MetaGenericParam::specialConstraints` / `::constraintTypes`,
// `ModuleLoader::convertGenericParams` rebuilds them into
// `GenericParamSymbol::constraints`), and the §14.2 RULE is one authority
// (`sema::typeParamGuarantees`, read through `paramGuarantees`).
//
// ── WHAT IS AND IS NOT COVERED ─────────────────────────────────────────────
//
// The rows below cover the GUARANTEE question for the kinds the §14.2 table
// states as scalar bounds. The TYPE bound (`where T: IFoo`) was already
// enforced at the importer (#3146 / #9209) and is not re-tested here.
//
// The rows that are GREEN on the base — the ADMITTING TWINS — are NOT gtest
// rows by the "a row that is green on the base pins nothing" rule, except
// where a corpus case cannot express the check: every one of them is a
// TWO-MODULE program, and the conformance corpus is single-module
// (`tests/conformance/cases/*.bzl` are one compilation unit each), so the
// corpus cannot carry them. They are the suite's two boundary controls, and
// each is RED under a plausible wrong fix (named in the commit body): a fix
// that refused every imported `where` clause naming an open type argument
// would fail both.
//
// The ONE-MODULE shapes around the fix — the same-module twin (already
// REFUSED before the fix, and refused after it) and the imported shapes that
// the corpus CAN carry — are left in the lane's probe directory under
// `corpus-candidates/` for the harvest lane.
//
// per §14.2 *A type parameter as the type argument* case 1, §14.2 bounds
// table, v0.363, #10105

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The DEPENDENCY: one exported generic class per §14.2 scalar bound kind, so
// a fix that reached only one kind leaves the other rows red.
//
// `public V: T;` is assigned by the constructor, so §7.9's must-initialize
// rule is satisfied for every kind and the ONLY diagnostic the rows below can
// produce is the §14.2 one.
const char* kLib =
    "module Lib;\n"
    "public class Cnn<T> where T: notnull\n"
    "  public V: T;\n"
    "  public constructor(v: T) V := v; end constructor;\n"
    "end Cnn;\n"
    "public class Ccl<T> where T: class\n"
    "  public V: T;\n"
    "  public constructor(v: T) V := v; end constructor;\n"
    "end Ccl;\n"
    "public class Cvl<T> where T: value\n"
    "  public V: T;\n"
    "  public constructor(v: T) V := v; end constructor;\n"
    "end Cvl;\n"
    "public class Cnw<T> where T: new()\n"
    "  public V: T;\n"
    "  public constructor(v: T) V := v; end constructor;\n"
    "end Cnw;\n";

// The IMPORTER: `W<B>` declares NO constraint on its own parameter, so `B`
// guarantees nothing, and the naming `Cnn<B>` (etc.) states the bound
// `B: notnull` (etc.) — which §14.2 case 1 decides AT THAT SITE, by `B`'s own
// constraints.
//
// The field is the NULLABLE form `Cnn<B>? := null`, so the naming is the only
// diagnostic the program can produce: a non-nullable field of a class type
// would also draw §7.9's must-initialize rule, which is not what these rows
// are about. The nullable RESULT form names the same instantiation (§14.1:
// "the nullable form `G<A>?` forms `G<A>`").
std::string appWithUnconstrainedArg(const std::string& cls) {
    return "module App;\n"
           "import Lib;\n"
           "public class W<B>\n"
           "  private _c: " + cls + "<B>? := null;\n"
           "end W;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    Console.WriteLine(\"ok\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The ADMITTING TWIN: the SAME imported class, the SAME naming `Cnn<B>`, but
// `B` now carries the constraint that GUARANTEES the bound (§14.2 case 1:
// "`P` satisfies the constraint exactly when its constraints guarantee it at
// every substitution they admit"). `where B: notnull` guarantees `notnull`,
// `where B: class` guarantees `class` (and `notnull`), `where B: value`
// guarantees `value` (and `notnull`), `where B: new()` guarantees `new()`.
std::string appWithGuaranteedArg(const std::string& cls,
                                  const std::string& bound) {
    return "module App;\n"
           "import Lib;\n"
           "public class W<B> where B: " + bound + "\n"
           "  private _c: " + cls + "<B>? := null;\n"
           "end W;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    Console.WriteLine(\"ok\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The CONCRETE twin: the same imported class named at a CONCRETE type
// argument, which the §14.2 concrete arm has always checked (#3146) and which
// this fix must not disturb.
std::string appWithConcreteArg(const std::string& cls,
                               const std::string& arg) {
    return "module App;\n"
           "import Lib;\n"
           "public class Program\n"
           "  private _c: " + cls + "<" + arg + ">? := null;\n"
           "  public static method Main(): int\n"
           "    Console.WriteLine(\"ok\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The §14.2 refusal this fix makes the importer emit — the same wording the
// one-module twin produces.
std::string guaranteeNeedle(const std::string& cls,
                            const std::string& bound) {
    return "type argument `B` does not satisfy the constraint `where T: " +
           bound + "` of `" + cls + "` (§14.2): the parameter `B` carries no "
           "constraint that guarantees it at every substitution its constraints "
           "admit";
}

// The program was REJECTED at compile time, with the §14.2 guarantee refusal
// among the diagnostics — and with a REAL location (a rejection, not a crash
// or a timeout: `failedAtCompileTimeWithRealLocation` excludes every synthetic
// outcome).
void expectGuaranteeRefusal(const JitResult& r, const std::string& needle) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, needle.c_str()));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The program was ADMITTED, compiled, linked and ran: it printed "ok" and
// exited 0.
void expectAdmittedAndRan(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
}

}  // namespace

// ===========================================================================
// T1 — an IMPORTED generic's `where T: notnull` is enforced at the importer
// when the type argument is a type parameter that guarantees nothing.
// Pre-fix: the importer compiled clean. // per §14.2 case 1, §14.2 bounds table
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_where_guarantee_10105,
           imported_notnull_guarantee_is_enforced) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"App", appWithUnconstrainedArg("Cnn")});
    auto r = runAotModules(mods, "App");
    expectGuaranteeRefusal(r, guaranteeNeedle("Cnn", "notnull"));
}

// ===========================================================================
// T2 — the same for `where T: value`. §14.2's table: "Non-nullable value
// types"; the guarantee question asks whether `B`'s own constraints admit a
// value type at every substitution. // per §14.2 case 1, §14.2 bounds table
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_where_guarantee_10105,
           imported_value_guarantee_is_enforced) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"App", appWithUnconstrainedArg("Cvl")});
    auto r = runAotModules(mods, "App");
    expectGuaranteeRefusal(r, guaranteeNeedle("Cvl", "value"));
}

// ===========================================================================
// T3 — the same for `where T: class`. §14.2's table: "Non-nullable reference
// types only"; an unconstrained `B` admits a value type, so the guarantee
// fails. // per §14.2 case 1, §14.2 bounds table
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_where_guarantee_10105,
           imported_class_guarantee_is_enforced) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"App", appWithUnconstrainedArg("Ccl")});
    auto r = runAotModules(mods, "App");
    expectGuaranteeRefusal(r, guaranteeNeedle("Ccl", "class"));
}

// ===========================================================================
// T4 — the same for `where T: new()`. §14.2's table: "Class types with a
// `public` parameterless constructor …; defaultable value types"; an
// unconstrained `B` guarantees neither. // per §14.2 case 1, §14.2 bounds table
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_where_guarantee_10105,
           imported_new_guarantee_is_enforced) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"App", appWithUnconstrainedArg("Cnw")});
    auto r = runAotModules(mods, "App");
    expectGuaranteeRefusal(r, guaranteeNeedle("Cnw", "new()"));
}

// ===========================================================================
// T5 — ★ THE ADMITTING TWIN (boundary control #1). The SAME imported class
// and the SAME naming, with the argument parameter carrying the constraint
// that GUARANTEES the bound: §14.2 case 1 admits it, so the importer must
// compile it, link it and RUN it. Red under a wrong fix that refused every
// imported `where` clause naming an open type argument. // per §14.2 case 1
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_where_guarantee_10105,
           imported_guaranteed_argument_is_still_admitted) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"App", appWithGuaranteedArg("Cnn", "notnull")});
    auto r = runAotModules(mods, "App");
    expectAdmittedAndRan(r);
}

// ===========================================================================
// T6 — ★ THE CONCRETE TWIN (boundary control #2). The same imported class
// named at a CONCRETE type argument — the §14.2 concrete arm, which has been
// checked at the importer since #3146 and which this fix must not disturb.
// Red under a wrong fix that refused every imported generic naming. // per §14.2
// ===========================================================================
BEZEL_TEST(xmod_imported_generic_where_guarantee_10105,
           imported_concrete_argument_is_still_admitted) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", kLib});
    mods.push_back({"App", appWithConcreteArg("Cnn", "int")});
    auto r = runAotModules(mods, "App");
    expectAdmittedAndRan(r);
}
