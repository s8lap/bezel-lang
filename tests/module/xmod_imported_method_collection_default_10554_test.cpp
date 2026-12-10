// Module — §22.5 / §15.4 / #10554: an IMPORTED METHOD's collection-literal
// parameter default reaches the importing module's call site exactly as it
// does in the defining module.
//
// THE RULE.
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
// THE DEFECT (#10554, MEASURED on the base `r30-c1` @ `a91d010cd`, two
// modules, a real `bezelc -c` + `bezelc --import lib.o`): the imported
// method's call was REFUSED —
//
//   main.bzl:6:24: call to `M`: parameter `xs` of an imported method declares
//   a default the dependency's metadata did not carry as a compile-time
//   value, so it cannot be materialized here — pass the argument explicitly
//   (§22.5, #3213)
//
// exit 1, where the same-module twin printed `3`.
//
// THE ROOT CAUSE. The default value crosses the module boundary as TEXT.
// `ModuleMetadataBuilder::renderConstExpr` renders a §22.5 parameter's `:=
// Expr` default into `MetaParam::defaultText`, and it has arms for literals,
// `default(T)`, folded const references and folded integer arithmetic — but
// none for `ast::CollectionLiteralExpr`. A collection-literal default
// therefore rendered as the EMPTY string, which the importer reads as "not
// materializable": sema's `importedDefaultTextIsMaterializable` declined it
// and the call was refused.
//
// THE FIX. The default's SYNTAX crosses the boundary, not a constant: the
// exporter renders the literal as written (each element folded by
// `renderConstExpr`, so a const reference inside the literal travels as its
// value and a bare name does not travel at all), and the importer RE-PARSES
// that text into an `ast::Expr` and hands it to codegen, which lowers it
// through the very helpers the LOCAL twin's literal goes through
// (`Emitter::importedDefaultArgValue` → `importedCollectionLiteralForFormal`
// → `materializeCollectionLiteralForArg`). So the imported and the
// same-module calls run the SAME lowering, against the SAME target type
// (§15.4), with the SAME §28.3 ownership rules.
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

// The dependency: an IMPORTED class whose methods declare COLLECTION-LITERAL
// defaults — an ARRAY (§15.4's sequence form), a DICTIONARY (§15.4's
// dictionary form — the `:` after the first element is what makes it a
// dictionary, A.7 `CollectionLiteral`), a NESTED literal, an EMPTY literal,
// and an ARRAY whose element type is WIDER than the literal's (§5.1's
// numeric widening).
//
// `Bump` mutates the collection it is given, so a row can observe that two
// calls do NOT share one collection (§22.5 "Evaluation timing": the default
// is materialized FRESH, per call).
const char* kLib =
    "module LibMethodDef; "
    "public class C "
    "  public method M(xs: Array<int> := [1, 2, 3]): int "
    "    return xs.Count; "
    "  end M; "
    "  public method First(xs: Array<int> := [1, 2, 3]): int "
    "    return xs[0]; "
    "  end First; "
    "  public method Bump(xs: Array<int> := [1, 2, 3]): int "
    "    xs.Add(99); "
    "    return xs.Count; "
    "  end Bump; "
    "  public static method S(xs: Array<int> := [4, 5]): int "
    "    return xs.Count; "
    "  end S; "
    "  public method Wide(xs: Array<long> := [1, 2, 3]): long "
    "    return xs[2]; "
    "  end Wide; "
    "  public method Nested(xs: Array<Array<int>> := [[1, 2], [3]]): int "
    "    return xs[1][0]; "
    "  end Nested; "
    "  public method Empty(xs: Array<int> := []): int "
    "    return xs.Count; "
    "  end Empty; "
    "  public method Dict(xs: Dictionary<string, long> := [\"a\": 1]): int "
    "    return xs.Count; "
    "  end Dict; "
    "  public method Gen<X>(xs: Array<int> := [1, 2, 3]): int "
    "    return xs.Count; "
    "  end Gen; "
    "end C; ";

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
// FRESH per call (§22.5 "Evaluation timing"), so the importing module owns
// exactly one collection per call — a leak here is a collection nobody
// disposed, a double free is one disposed twice.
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
        "module AppMethodDef; "
        "import System; "
        "import LibMethodDef; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibMethodDef", kLib},
                          ModuleSource{"AppMethodDef", app}},
                         "AppMethodDef");
}

} // namespace

// ROW 1 — the issue's own repro: an imported method whose parameter default
// is a COLLECTION LITERAL, called with the argument omitted. §22.5
// materializes the default fresh at the call site; §15.4 makes the
// parameter's declared type the literal's target type.
//
// BEFORE the fix: the call was REFUSED ("declares a default the dependency's
// metadata did not carry as a compile-time value"). AFTER: `3`.
BEZEL_TEST(xmod_imported_method_collection_default_10554,
           imported_array_default_reaches_the_method) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibMethodDef.C().M()).ToString()); ");
    expectClean(r, 0, std::string("3\n"));
}

// ROW 2 — the literal's VALUE, not just its count: the first element of the
// imported default is `1`, so the callee observes the literal itself and not
// an empty collection.
//
// BEFORE the fix: the call was REFUSED. AFTER: `1`.
BEZEL_TEST(xmod_imported_method_collection_default_10554,
           imported_array_default_carries_its_elements) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibMethodDef.C().First()).ToString()); ");
    expectClean(r, 0, std::string("1\n"));
}

// ROW 3 — the other literal FORMS and the other ELEMENT shapes travel the
// same way: a DICTIONARY default (A.7's `:` form), an EMPTY literal, a
// NESTED literal (`Array<Array<int>>`), and an ARRAY whose element type is
// WIDER than the literal's (§5.1's numeric widening, `Array<long> := [1,
// 2, 3]`).
//
// BEFORE the fix: every one of these calls was REFUSED. AFTER: `1` (the
// dictionary's entry count), `0` (the empty literal's count), `3` (the
// nested literal's inner element), `3` (the widened element's value).
BEZEL_TEST(xmod_imported_method_collection_default_10554,
           imported_dictionary_empty_nested_and_widened_defaults_reach_the_method) {
    JitResult r = runApp(
        "    var c := new LibMethodDef.C(); "
        "    Console.WriteLine((c.Dict()).ToString()); "
        "    Console.WriteLine((c.Empty()).ToString()); "
        "    Console.WriteLine((c.Nested()).ToString()); "
        "    Console.WriteLine((c.Wide()).ToString()); ");
    expectClean(r, 0, std::string("1\n0\n3\n3\n"));
}

// ROW 4 — §22.5 "Evaluation timing": the default is materialized FRESH, per
// call, so two calls do not share one collection. The first call's
// collection is mutated inside the dependency; the second call's is not.
//
// BEFORE the fix: the calls were REFUSED. AFTER: `4` then `3`.
BEZEL_TEST(xmod_imported_method_collection_default_10554,
           imported_collection_default_is_fresh_per_call) {
    JitResult r = runApp(
        "    var c := new LibMethodDef.C(); "
        "    Console.WriteLine((c.Bump()).ToString()); "
        "    Console.WriteLine((c.M()).ToString()); ");
    expectClean(r, 0, std::string("4\n3\n"));
}

// ROW 5 — the default materializes the same way for a STATIC method, for an
// INSTANCE method, and for a GENERIC method (§14.1's method-level type
// parameter): the channel is the parameter's, not the receiver's.
//
// BEFORE the fix: every one of these calls was REFUSED. AFTER: `2`, `3`,
// `3`.
BEZEL_TEST(xmod_imported_method_collection_default_10554,
           imported_static_instance_and_generic_method_defaults_reach_the_method) {
    JitResult r = runApp(
        "    var c := new LibMethodDef.C(); "
        "    Console.WriteLine((LibMethodDef.C.S()).ToString()); "
        "    Console.WriteLine((c.M()).ToString()); "
        "    Console.WriteLine((c.Gen<int>()).ToString()); ");
    expectClean(r, 0, std::string("2\n3\n3\n"));
}

// ROW 6 — the §28.3 ownership half: 200 calls, each materializing its own
// collection. The importer must own exactly ONE fresh collection per call —
// a leak is a collection nobody disposed, a double free is one disposed
// twice. (A one-shot leak repro hides under the sanitizer's noise, so the
// loop is 200×.)
//
// BEFORE the fix: the calls were REFUSED. AFTER: `600` (200 × 3).
BEZEL_TEST(xmod_imported_method_collection_default_10554,
           imported_collection_default_is_fresh_and_leak_free_per_call) {
    JitResult r = runApp(
        "    var c := new LibMethodDef.C(); "
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      n := n + c.M(); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("600\n"));
}

} // namespace bezel::module
