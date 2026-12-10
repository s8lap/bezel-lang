// Module — §22.10 / §22.5 / §15.4 / #10560: an IMPORTED class's §22.10
// PRIMARY-CONSTRUCTOR default that is NOT a compile-time constant reaches the
// importer as the SYNTAX the exporter's own compiler lowered, and the
// importing construction observes the value the defining module observed.
//
// THE RULE.
//
// §22.5 (v0.361), *Optional parameters and named arguments*, *Permitted
// default-value expressions*, admits a default-value expression that
//   - "be a literal, constant, or `default(T)`";
//   - "call static methods, including factory methods that return owned
//      instances";
//   - "read other static state";
//   - "read other parameters appearing earlier in the same parameter list".
//
// §22.5 *Evaluation timing* makes the default FRESH per call ("The expression
// is re-evaluated every time a caller omits the parameter"), so such a default
// is NOT a constant: the importer has to LOWER it, not fold it. §22.5 *Where
// a default is evaluated* allows exactly that: the default "is evaluated by
// the callee, or by code generated at the call site against the callee's
// signature, at the implementation's choice".
//
// §22.10 (v0.361), *primary constructors*, is the channel a §22.10 primary-
// constructor parameter's default rides.
//
// THE DEFECT (#10560, MEASURED on the base `c628371fd` — two modules, a real
// `bezelc -c` + `bezelc --import lib.o`; the SAME-MODULE twin in the last
// column):
//
//   | the dependency's primary constructor | imported | same-module twin |
//   |---|---|---|
//   | `class C(a: int := Counter.Next())` | `0` | `1` |
//   | `class P(xs: Array<Product> := [new Product(1)])` | an IndexOutOfRange | `1` |
//   | `class E(x: int, xs: Array<int> := [x])` | REFUSED: "required parameter
//     `xs` is not supplied (§22.5)" | `7` |
//
// THE ROOT CAUSE. The §22.10 default crossed the boundary ONLY as its
// CONSTANT-FOLDED form (`MetaMember::posParamDefaultText`, rendered by
// `ModuleMetadataBuilder::renderConstExpr`), which folds only a literal, a
// `default(T)` and a folded const reference. Every other default rendered ""
// — and an empty text is indistinguishable from "this parameter has NO
// default": the importer read the parameter as REQUIRED (the false reject),
// and where the omission was admitted the §22.8 step-0 slot kept its calloc
// zero (the silent wrong value).
//
// THE FIX. The exporter carries the default's SOURCE TEXT alongside the
// folded form (on its own wire record, emitted only when the folded form is
// empty), and the importer re-parses that text in a synthetic re-declaration
// of the class, remaps its symbols onto the REAL imported ones, and attaches
// the RESOLVED expression to the imported parameter's `ast::Param::
// defaultValue` slot — the slot the LOCAL twin fills — so codegen's
// `positionalParamDefaultValue` takes its LOCAL arm and the two sides run the
// SAME lowering.
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from
// the modules' own `import` declarations.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

namespace bezel::module {

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The dependency: a class whose §22.10 primary constructor carries a default
// of each §22.5 shape the folded form cannot express.
//
//   * `Counter.Next()` — "call static methods";
//   * `[new Product(1)]` — a collection literal whose element is a
//     construction (§15.4 makes the PARAMETER's declared type the literal's
//     target type, so the literal is LOWERED, never folded);
//   * `[x]` — "read other parameters appearing earlier in the same parameter
//     list" (the earlier parameter `x` is read through the object's storage
//     slot, which the §22.10 capture enumeration creates).
//
// The nested-literal case (`[[1, 2], [3]]`) is deliberately NOT covered here:
// it is already fixed (#10536), and its nested shape leaks its inner arrays —
// a PRE-EXISTING defect already filed as #7053, which the SAME-MODULE twin
// leaks identically.
const char* kLib =
    "module LibDef; "
    "public class Counter "
    "  private static _n: int; "
    "  public static method Next(): int "
    "    _n := _n + 1; "
    "    return _n; "
    "  end Next; "
    "end Counter; "
    "public class Product "
    "  private _v: int; "
    "  public constructor(v: int) "
    "    _v := v; "
    "  end constructor; "
    "  public method V(): int "
    "    return _v; "
    "  end V; "
    "end Product; "
    "public class C(a: int := Counter.Next()) "
    "  public method Get(): int "
    "    return a; "
    "  end Get; "
    "end C; "
    "public class P(xs: Array<Product> := [new Product(1)]) "
    "  public method Get(): int "
    "    return xs[0].V(); "
    "  end Get; "
    "end P; "
    "public class E(x: int, xs: Array<int> := [x]) "
    "  public method Get(): int "
    "    return xs[0]; "
    "  end Get; "
    "end E; "
    "public class G<T>(a: int := Counter.Next()) "
    "  public method Get(): int "
    "    return a; "
    "  end Get; "
    "end G; "
    // fix #10589 (§19.3 / §22.10, v0.361): a FIELD initializer's LAMBDA, whose
    // OWN parameter shadows a field of the same name. The lambda parameter is
    // not a primary-constructor parameter: its value arrives as the closure's
    // own argument, so the importer must carry it verbatim and must NOT remap
    // it by name onto the imported field `Count`.
    "public class H<T> "
    "  public Count: int := 1000; "
    "  public F: (int) -> int := lambda(Count: int) => Count + 10; "
    "  public method Run(): int "
    "    return F(5); "
    "  end Run; "
    "end H; ";

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

JitResult runApp(const std::string& appBody) {
    std::string app =
        "module AppDef; "
        "import System; "
        "import LibDef; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibDef", kLib},
                          ModuleSource{"AppDef", app}},
                         "AppDef");
}

} // namespace

// ROW 1 — §22.5 "call static methods": the default `Counter.Next()` is
// evaluated by the importing construction, and it observes the value the
// defining module observed.
//
// BEFORE the fix: the imported construction observed a ZERO (the §22.8
// step-0 slot kept its calloc zero). AFTER: `1` — the same-module twin's
// value.
BEZEL_TEST(xmod_imported_posparam_default_10560,
           imported_primary_ctor_default_calls_a_static_method) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibDef.C().Get()).ToString()); ");
    didNotCrash(r, 0, std::string("1\n"));
}

// ROW 2 — §15.4 / §22.5: a COLLECTION-LITERAL default whose element is a
// CONSTRUCTION (`[new Product(1)]`). The literal is LOWERED against the
// parameter's declared type (`Array<Product>`), not folded.
//
// BEFORE the fix: the imported construction observed an EMPTY collection —
// the program raised `System.IndexOutOfRangeException`. AFTER: `1` — the
// same-module twin's value.
BEZEL_TEST(xmod_imported_posparam_default_10560,
           imported_primary_ctor_default_builds_a_collection) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibDef.P().Get()).ToString()); ");
    didNotCrash(r, 0, std::string("1\n"));
}

// ROW 3 — §22.5 "read other parameters appearing earlier in the same
// parameter list": the default `[x]` reads the EARLIER primary-constructor
// parameter `x`, whose value lives in the object's storage slot (§22.10's
// capture enumeration) and whose value the importing construction supplies as
// the explicit argument `7`.
//
// BEFORE the fix: the construction was REFUSED — "`new E`: required parameter
// `xs` is not supplied (§22.5)" — because the importer read the parameter as
// having NO default. AFTER: `7` — the same-module twin's value.
BEZEL_TEST(xmod_imported_posparam_default_10560,
           imported_primary_ctor_default_reads_an_earlier_parameter) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibDef.E(7).Get()).ToString()); ");
    didNotCrash(r, 0, std::string("7\n"));
}

// ROW 4 — §22.5 *Evaluation timing*: the default is FRESH per call, so two
// constructions do not share one value. `Counter.Next()` advances the
// dependency's counter, so the two constructions observe `1` then `2` — the
// same-module twin's sequence.
//
// BEFORE the fix: both constructions observed a ZERO (and the counter never
// advanced, because the default was never evaluated at all). AFTER: `1` then
// `2`.
BEZEL_TEST(xmod_imported_posparam_default_10560,
           imported_primary_ctor_default_is_fresh_per_construction) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibDef.C().Get()).ToString()); "
        "    Console.WriteLine((new LibDef.C().Get()).ToString()); ");
    didNotCrash(r, 0, std::string("1\n2\n"));
}

// ROW 5 — the SUPPLIED-ARGUMENT twin of row 3: an explicit argument still
// overrides the default, and the construction that SUPPLIES the earlier
// parameter observes the default reading THAT value (not the default's own).
//
// BEFORE the fix: REFUSED (the false reject of row 3). AFTER: `3` — the
// same-module twin's value.
BEZEL_TEST(xmod_imported_posparam_default_10560,
           imported_primary_ctor_default_reads_the_supplied_earlier_parameter) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibDef.E(3).Get()).ToString()); "
        "    Console.WriteLine((new LibDef.E(9).Get()).ToString()); ");
    didNotCrash(r, 0, std::string("3\n9\n"));
}

// ROW 6 — the GENERIC-CLASS shape: an imported GENERIC class's §22.10
// primary-constructor default that is not a constant. An imported generic
// class is MONOMORPHIZED by the consumer (§2.8.2 clause 2), so the default is
// lowered under the instantiation's type arguments — the same substitution the
// LOCAL side lowers its own default under.
//
// BEFORE the fix: the imported construction observed a ZERO (the same defect,
// on the monomorphized path). AFTER: `1` — the same-module twin's value.
BEZEL_TEST(xmod_imported_posparam_default_10560,
           imported_generic_primary_ctor_default_calls_a_static_method) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibDef.G<int>().Get()).ToString()); ");
    didNotCrash(r, 0, std::string("1\n"));
}

// ROW 7 — fix #10589 (§19.3 / §22.10, v0.361): a FIELD initializer's LAMBDA
// whose own PARAMETER shadows a field of the same name.
//
// The lambda's parameter is NOT a §22.10 primary-constructor parameter: its
// value arrives as the closure's own argument. The importer has no parameter
// frame for the primary constructor, so the §22.5 remap arm binds a
// primary-constructor parameter's read to the object's storage slot — but that
// arm must not touch a LAMBDA's parameter, whose value the closure carries.
//
// BEFORE the fix: the imported `F(5)` answered `1010` — the FIELD `Count`
// (1000) plus 10 — where the same-module twin answered `15` — the PARAMETER
// (5) plus 10. AFTER: `15`.
BEZEL_TEST(xmod_imported_posparam_default_10560,
           imported_field_lambda_parameter_is_not_remapped_onto_a_field) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibDef.H<int>()).Run().ToString()); ");
    didNotCrash(r, 0, std::string("15\n"));
}

} // namespace bezel::module
