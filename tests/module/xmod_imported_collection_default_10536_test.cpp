// Module — §22.10 / §22.5 / §15.4 / #10536: an IMPORTED class's
// primary-constructor COLLECTION-LITERAL default reaches the importing
// module's construction site exactly as it does in the defining module.
//
// THE RULE.
//
// §22.10 (v0.361), *primary constructors*: a class's parenthesized
// parameter list is its primary constructor, and §22.8 step 0 is the CALLER's
// step — the primary-constructor parameter values are captured into the
// instance's fields at the construction site.
//
// §22.5 (v0.361), *Optional parameters and named arguments*: a parameter may
// declare a default, and the default "is evaluated by the callee, or by code
// generated at the call site against the callee's signature, at the
// implementation's choice" — and "each call that omits a parameter
// materializes the default expression's value fresh, per call".
//
// §15.4 (v0.361), *Collection literals*: "A collection literal has no
// standalone type. It is well-typed only in a context that provides the
// target type" — and a §22.5 default value is one of those contexts, so the
// PARAMETER's declared type is the literal's target type.
//
// THE DEFECT (#10536, MEASURED on the base `r30-c1` @ `b6b8bb5fb`, two
// modules, a real `bezelc -c` + `bezelc --import lib.o`): the imported
// class's construction observed an EMPTY collection where the same-module
// twin observed `[1, 2, 3]` — `new AB().Get()` printed `0` instead of `3`,
// and a class carrying `xs: Array<int> := [1, 2, 3]`,
// `d: Dictionary<string, long> := ["a": 1]`, `n: [2]int := [4, 5]` printed
// `0` instead of `8`. A SCALAR default (`a: int := 5`) crossed the boundary
// correctly.
//
// THE ROOT CAUSE. The default value crosses the module boundary as TEXT.
// `ModuleMetadataBuilder::renderConstExpr` renders a §22.10 primary-
// constructor parameter's `:= Expr` default into
// `MetaMember::posParamDefaultText` (the `REC_POSPARAM_DEFAULT` record), and
// it has arms for literals, `default(T)`, folded const references and folded
// integer arithmetic — but none for `ast::CollectionLiteralExpr`. A
// collection-literal default therefore rendered as the EMPTY string, which
// the importer reads as "no default": `ModuleLoader` copies the text onto
// the synthetic `ast::Param`, codegen's `positionalParamDefaultValue`
// finds neither a `defaultValue` expression nor a foldable `defaultText`,
// and the §22.8 step-0 slot keeps its calloc zero.
//
// THE FIX. The default's SYNTAX crosses the boundary, not a constant: the
// exporter renders the literal as written (each element folded by
// `renderConstExpr`, so a const reference inside the literal travels as its
// value and a bare name does not travel at all), and the importer
// RE-PARSES that text into an `ast::Expr` and hands it to codegen, which
// lowers it through the very helpers the LOCAL twin's literal goes through
// (`positionalParamDefaultValue`'s local arm → `lowerPositionalSlotLiteral`
// → `materializeCollectionLiteralForArg`). So the imported and the
// same-module constructions run the SAME lowering, against the SAME target
// type (§15.4), with the SAME §28.3 ownership rules.
//
// ⚠ Every row is RED on the base. The SAME-MODULE twin of each program
// (green on the base — it is what the imported program must agree with) is
// a conformance-corpus candidate, not a gtest row (lane contract §7).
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

// The dependency: three §22.10 primary constructors whose defaults are
// collection literals — an ARRAY (§15.4's sequence form), a DICTIONARY
// (§15.4's dictionary form — the `:` after the first element is what makes
// it a dictionary, A.7 `CollectionLiteral`) and an INLINE ARRAY (§15.1's
// `[N]T` value type, whose default is the SAME literal node with a
// different target type).
//
// `AB` also mutates its captured `xs` in `Bump`, so a row can observe that
// two constructions do NOT share one collection (§22.5 "Evaluation timing":
// the default is materialized FRESH, per call).
const char* kLib =
    "module LibColl; "
    "public class AB(xs: Array<int> := [1, 2, 3]) "
    "  public method Get(): int "
    "    return xs.Count; "
    "  end Get; "
    "  public method First(): int "
    "    return xs[0]; "
    "  end First; "
    "  public method Bump(): int "
    "    xs.Add(99); "
    "    return xs.Count; "
    "  end Bump; "
    "end AB; "
    "public class Box(xs: Array<int> := [1, 2, 3], "
    "                 d: Dictionary<string, long> := [\"a\": 1], "
    "                 n: [2]int := [4, 5]) "
    "  public method Get(): int "
    "    return xs.Count + d.Count + n[0]; "
    "  end Get; "
    "end Box; ";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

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
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
//
// This is the §28.3 half of the fix: the importer materializes the default
// FRESH per construction (§22.5 "Evaluation timing"), so the importing
// module owns exactly one collection per construction — a leak here is a
// collection nobody disposed, a double free is one disposed twice.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

JitResult runApp(const std::string& appBody) {
    std::string app =
        "module AppColl; "
        "import System; "
        "import LibColl; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibColl", kLib},
                          ModuleSource{"AppColl", app}},
                         "AppColl");
}

} // namespace

// ROW 1 — the issue's own repro: an imported class whose primary-
// constructor default is a COLLECTION LITERAL, constructed with the
// argument omitted. §22.5 materializes the default fresh at the call site;
// §15.4 makes the parameter's declared type the literal's target type.
//
// BEFORE the fix: `0` (the §22.8 step-0 slot kept its calloc zero — the
// imported class observed an EMPTY collection). AFTER: `3`.
BEZEL_TEST(xmod_imported_collection_default_10536,
           imported_array_default_reaches_the_constructor) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibColl.AB().Get()).ToString()); ");
    expectClean(r, 0, std::string("3\n"));
}

// ROW 2 — the issue's second measurement: a DICTIONARY default and an
// INLINE-ARRAY default travel the same way the ARRAY default does. The
// inline array is a §15.1 VALUE type built IN PLACE (an `[N x T]`
// aggregate), so it exercises the other half of the collection-literal
// lowering; the dictionary exercises the other literal FORM (A.7's `:`).
//
// BEFORE the fix: `0`. AFTER: `8` (3 elements + 1 entry + the inline
// array's first element, 4).
BEZEL_TEST(xmod_imported_collection_default_10536,
           imported_dictionary_and_inline_array_defaults_reach_the_constructor) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibColl.Box().Get()).ToString()); ");
    expectClean(r, 0, std::string("8\n"));
}

// ROW 3 — §22.5 "Evaluation timing": the default is materialized FRESH, per
// call, so two constructions do not share one collection. The first
// construction's collection is mutated in the dependency; the second
// construction's is not.
//
// BEFORE the fix: `4` then `0` (the second construction had no default at
// all). AFTER: `4` then `3`.
BEZEL_TEST(xmod_imported_collection_default_10536,
           imported_collection_default_is_fresh_per_construction) {
    JitResult r = runApp(
        "    var a := new LibColl.AB(); "
        "    Console.WriteLine(a.Bump().ToString()); "
        "    var b := new LibColl.AB(); "
        "    Console.WriteLine(b.Get().ToString()); ");
    expectClean(r, 0, std::string("4\n3\n"));
}

// ROW 4 — the §28.3 ownership half: 200 constructions, each materializing
// its own collection. The importer must own exactly ONE fresh collection per
// construction — a leak is a collection nobody disposed, a double free is
// one disposed twice. (A one-shot leak repro hides under the sanitizer's
// noise, so the loop is 200×.)
//
// BEFORE the fix: `0` (nothing was materialized at all). AFTER: `2200`
// (200 × (3 + 8)).
BEZEL_TEST(xmod_imported_collection_default_10536,
           imported_collection_default_is_fresh_and_leak_free_per_construction) {
    JitResult r = runApp(
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      var a := new LibColl.AB(); "
        "      var b := new LibColl.Box(); "
        "      n := n + a.Get() + b.Get(); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("2200\n"));
}

} // namespace bezel::module
