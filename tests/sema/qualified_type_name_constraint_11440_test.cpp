// Spec-derived regression test for issue #11440.
//
// §14.2 *Constraints*, §2.2 *Imports*, §2.7 rule 2 *Name resolution for
// dotted names*, v0.377.
//
// THE RULE. §14.2 (spec v0.377), verbatim:
//
//   "The `where` clause restricts the substitutions a type parameter accepts
//   ... `where T: IFoo` | Non-nullable types conforming to `IFoo` ... The
//   diagnostic is at the instantiation site, naming the class and the
//   constraint"
//
// and the §14.2 rule's own placement — the check is AT THE INSTANTIATION
// SITE. §2.7 rule 2 makes a QUALIFIED spelling the SAME reference as the
// BARE one ("a qualified name denotes the same entity as the bare one"), and
// §2.2's rule makes the alias an "additional qualifier, not a rename" — so
// the check is asked at every spelling of one reference, or at none.
//
// THE DEFECT. The `where` clause of an IMPORTED generic type was checked
// when the type was named BARE and skipped when the same type was named
// QUALIFIED. The trigger is the DOTTED SPELLING, not the module boundary:
// the qualified spelling was accepted even inside the DECLARING module
// itself, with no import in sight.
//
// MEASURED on the base (r49-batch49p @ 73022ecbf, build/bezelc, AOT): with
// `public class Box<T> where T: IThing` in an imported module `Lib`, the
// importer's `new Lib.Box<int>()` compiled clean, printed `ok` and exited 0
// — with NO diagnostic at any severity — while the very same instantiation
// spelled BARE (`new Box<int>()`, under `import Lib;`) and the very same
// class declared in the importing module were both REFUSED with
// "type argument `int` does not satisfy the constraint `where T: IThing`
// (§14.2)".
//
// THE ROWS. Every row below is RED on the base: the base ADMITS the program
// (no diagnostic at all), so the refusal assertions fail. The admitting
// twins — the conforming type argument at the same spelling, the bare
// spelling of the same reference, an unconstrained generic — are GREEN on
// the base and on the fix; they are carried in the producer's probe
// directory under `corpus-candidates/` (a spec-decided verdict belongs to
// the conformance corpus, not to a gtest row that would pin nothing).
//
// The method-REFERENCE spelling (`Lib.Box<int>.Get`) is GREEN on the base —
// the expression-position use-site check (#3160) already asks the question
// there — so it is a corpus candidate too, not a row.
//
// All rows are on the `runAot` / `runAotModules` oracles (the in-process JIT
// harness is deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The §14.2 refusal — the compiler's own wording, which names the type
// argument and the constraint (§14.2: "naming the class and the constraint").
void expectConstraintRefused(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `int` does not satisfy the constraint"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "where T: IThing"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§14.2"));
}

// The DECLARING module — `Lib`, with the constrained generic and a type
// that does NOT satisfy the constraint.
std::string libModule() {
    return
        "module Lib;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public interface IThing\n"
        "end IThing;\n"
        "public class Box<T> where T: IThing\n"
        "  public v: T?;\n"
        "  public method Get(): T? => this.v;\n"
        "end Box;\n";
}

// The importing module's body, with the qualified name at the position the
// caller wants. `body` is the whole `App` module's text.
std::string appModule(const std::string& body) {
    return
        "module App;\n"
        "import Lib;\n"
        "import System;\n" + body;
}

// `new Lib.Box<int>()` — the `new` position.
std::string appNew() {
    return appModule(
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b := new Lib.Box<int>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// `var b: Lib.Box<int>? := null;` — the LOCAL position.
std::string appLocal() {
    return appModule(
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b: Lib.Box<int>? := null;\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// `private _b: Lib.Box<int>? := null;` — the FIELD position.
std::string appField() {
    return appModule(
        "public class Holder\n"
        "  private _b: Lib.Box<int>? := null;\n"
        "end Holder;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// `public method Take(b: Lib.Box<int>?): int` — the PARAMETER position.
std::string appParameter() {
    return appModule(
        "public class Program\n"
        "  public static method Take(b: Lib.Box<int>?): int\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Take;\n"
        "  public static method Main(): int\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// `public method Give(): Lib.Box<int>? => null;` — the RETURN position.
std::string appReturn() {
    return appModule(
        "public class Giver\n"
        "  public method Give(): Lib.Box<int>? => null;\n"
        "end Giver;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// `public class Derived : Lib.Box<int>` — the BASE LIST position.
std::string appBaseList() {
    return appModule(
        "public class Derived : Lib.Box<int>\n"
        "end Derived;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// `var a: Array<Lib.Box<int>> := ...` — the TYPE ARGUMENT position.
std::string appTypeArgument() {
    return appModule(
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var a: Array<Lib.Box<int>> := new Array<Lib.Box<int>>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
}

// `Use<Lib.Box<int>>(null)` — the METHOD TYPE ARGUMENT position: the
// generic method's own type-argument list names the qualified type.
std::string appMethodTypeArgument() {
    return appModule(
        "public class Program\n"
        "  public static method Use<T>(x: T?): int\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    return Use<Lib.Box<int>>(null);\n"
        "  end Main;\n"
        "end Program;\n");
}

// The IMPORT-ALIAS spelling — `import Lib as L;` then `L.Box<int>`. §2.2's
// rule: "the alias is an additional qualifier, not a rename" — the same
// reference, the same constraint.
std::string appAliasQualified() {
    return
        "module App;\n"
        "import Lib as L;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b: L.Box<int> := new L.Box<int>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The SELF-QUALIFIED spelling — the qualified name inside the DECLARING
// module itself. The issue's decisive row: the trigger is the dotted
// SPELLING, not the module boundary and not the import.
std::string selfQualified() {
    return
        "module Lib;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public interface IThing\n"
        "end IThing;\n"
        "public class Box<T> where T: IThing\n"
        "  public v: T?;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b: Lib.Box<int> := new Lib.Box<int>();\n"
        "    Console.WriteLine(\"ok\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

JitResult runTwoModules(const std::string& app) {
    std::vector<ModuleSource> mods;
    mods.push_back({"Lib", libModule()});
    mods.push_back({"App", app});
    return runAotModules(mods, "App");
}

}  // namespace

// The `new` position — the issue's own repro.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_new_expression_is_refused) {
    expectConstraintRefused(runTwoModules(appNew()));
}

// The LOCAL position.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_local_declaration_is_refused) {
    expectConstraintRefused(runTwoModules(appLocal()));
}

// The FIELD position.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_field_declaration_is_refused) {
    expectConstraintRefused(runTwoModules(appField()));
}

// The PARAMETER position.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_parameter_is_refused) {
    expectConstraintRefused(runTwoModules(appParameter()));
}

// The RETURN position.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_return_type_is_refused) {
    expectConstraintRefused(runTwoModules(appReturn()));
}

// The BASE LIST position.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_base_list_is_refused) {
    expectConstraintRefused(runTwoModules(appBaseList()));
}

// The TYPE ARGUMENT position.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_type_argument_is_refused) {
    expectConstraintRefused(runTwoModules(appTypeArgument()));
}

// The METHOD TYPE ARGUMENT position.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_qualified_type_name_at_a_method_type_argument_is_refused) {
    expectConstraintRefused(runTwoModules(appMethodTypeArgument()));
}

// The IMPORT-ALIAS spelling — the same reference under a different
// qualifier (§2.2's rule).
BEZEL_TEST(qualified_type_name_constraint_11440,
           an_alias_qualified_type_name_is_refused) {
    expectConstraintRefused(runTwoModules(appAliasQualified()));
}

// The SELF-QUALIFIED spelling — the dotted spelling inside the declaring
// module itself. The issue's decisive row: the trigger is the SPELLING, not
// the module boundary.
BEZEL_TEST(qualified_type_name_constraint_11440,
           a_self_qualified_type_name_is_refused) {
    expectConstraintRefused(runAot(selfQualified()));
}
