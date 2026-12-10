// Module — §22.5 / §15.4 / #10559: an IMPORTED explicit CONSTRUCTOR's
// collection-literal parameter default reaches the importing module's
// construction site exactly as it does in the defining module.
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
// THE DEFECT (#10559, MEASURED on the base `r30-c1` @ `a91d010cd`, two
// modules, a real `bezelc -c` + `bezelc --import lib.o`): the imported
// construction was REFUSED —
//
//   main.bzl:6:24: `new C`: parameter `xs` of an imported constructor declares
//   a default the dependency's metadata did not carry as a compile-time
//   value, so it cannot be materialized here — pass the argument explicitly
//   (§22.5, #3082)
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
// and the construction was refused.
//
// THE FIX. The default's SYNTAX crosses the boundary, not a constant: the
// exporter renders the literal as written (each element folded by
// `renderConstExpr`, so a const reference inside the literal travels as its
// value and a bare name does not travel at all), and the importer RE-PARSES
// that text into an `ast::Expr` and hands it to codegen, which lowers it
// through the very helpers the LOCAL twin's literal goes through
// (`Emitter::importedCtorDefaultArgValue` →
// `importedCollectionLiteralForFormal` → `materializeCollectionLiteralForArg`)
// — the SAME helper the §22.5 METHOD-parameter channel uses (#10554), so the
// two channels cannot drift.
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

// The dependency: an IMPORTED class with an EXPLICIT constructor whose
// parameter default is a COLLECTION LITERAL, plus the other literal FORMS and
// element shapes (§15.4's dictionary form — the `:` after the first element
// is what makes it a dictionary, A.7 `CollectionLiteral` — a NESTED literal,
// an EMPTY literal, and an ARRAY whose element type is WIDER than the
// literal's, §5.1's numeric widening).
//
// `Bump` mutates the collection the constructor captured, so a row can observe
// that two constructions do NOT share one collection (§22.5 "Evaluation
// timing": the default is materialized FRESH, per construction).
const char* kLib =
    "module LibCtorDef; "
    "public class C "
    "  private _xs: Array<int>; "
    "  public constructor(xs: Array<int> := [1, 2, 3]) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _xs.Count; "
    "  end Get; "
    "  public method First(): int "
    "    return _xs[0]; "
    "  end First; "
    "  public method Bump(): int "
    "    _xs.Add(99); "
    "    return _xs.Count; "
    "  end Bump; "
    "end C; "
    "public class Wide "
    "  private _xs: Array<long>; "
    "  public constructor(xs: Array<long> := [1, 2, 3]) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Get(): long "
    "    return _xs[2]; "
    "  end Get; "
    "end Wide; "
    "public class Nested "
    "  private _xs: Array<Array<int>>; "
    "  public constructor(xs: Array<Array<int>> := [[1, 2], [3]]) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _xs[1][0]; "
    "  end Get; "
    "end Nested; "
    "public class Empty "
    "  private _xs: Array<int>; "
    "  public constructor(xs: Array<int> := []) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _xs.Count; "
    "  end Get; "
    "end Empty; "
    "public class Dict "
    "  private _xs: Dictionary<string, long>; "
    "  public constructor(xs: Dictionary<string, long> := [\"a\": 1]) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _xs.Count; "
    "  end Get; "
    "end Dict; "
    // An INLINE-ARRAY formal (§15.1's `[3]int`), whose default is an
    // inline-array aggregate — a different lowering from the heap family
    // above: the aggregate is built IN PLACE, in the formal's own storage.
    "public class Inline "
    "  private _xs: [3]int; "
    "  public constructor(xs: [3]int := [1, 2, 3]) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _xs[2]; "
    "  end Get; "
    "end Inline; ";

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
        "module AppCtorDef; "
        "import System; "
        "import LibCtorDef; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibCtorDef", kLib},
                          ModuleSource{"AppCtorDef", app}},
                         "AppCtorDef");
}

} // namespace

// ROW 1 — the issue's own repro: an imported EXPLICIT constructor whose
// parameter default is a COLLECTION LITERAL, constructed with the argument
// omitted. §22.5 materializes the default fresh at the construction site;
// §15.4 makes the parameter's declared type the literal's target type.
//
// BEFORE the fix: the construction was REFUSED ("declares a default the
// dependency's metadata did not carry as a compile-time value"). AFTER: `3`.
BEZEL_TEST(xmod_imported_ctor_collection_default_10559,
           imported_array_default_reaches_the_constructor) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibCtorDef.C().Get()).ToString()); ");
    expectClean(r, 0, std::string("3\n"));
}

// ROW 2 — the literal's VALUE, not just its count: the first element of the
// imported default is `1`, so the constructed instance observes the literal
// itself and not an empty collection.
//
// BEFORE the fix: the construction was REFUSED. AFTER: `1`.
BEZEL_TEST(xmod_imported_ctor_collection_default_10559,
           imported_array_default_carries_its_elements) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibCtorDef.C().First()).ToString()); ");
    expectClean(r, 0, std::string("1\n"));
}

// ROW 3 — the other literal FORMS and the other ELEMENT shapes travel the
// same way: a DICTIONARY default (A.7's `:` form), an EMPTY literal, a
// NESTED literal (`Array<Array<int>>`), and an ARRAY whose element type is
// WIDER than the literal's (§5.1's numeric widening, `Array<long> := [1,
// 2, 3]`).
//
// BEFORE the fix: every one of these constructions was REFUSED. AFTER: `1`
// (the dictionary's entry count), `0` (the empty literal's count), `3` (the
// nested literal's inner element), `3` (the widened element's value).
BEZEL_TEST(xmod_imported_ctor_collection_default_10559,
           imported_dictionary_empty_nested_and_widened_defaults_reach_the_constructor) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibCtorDef.Dict().Get()).ToString()); "
        "    Console.WriteLine((new LibCtorDef.Empty().Get()).ToString()); "
        "    Console.WriteLine((new LibCtorDef.Nested().Get()).ToString()); "
        "    Console.WriteLine((new LibCtorDef.Wide().Get()).ToString()); ");
    expectClean(r, 0, std::string("1\n0\n3\n3\n"));
}

// ROW 4 — §22.5 "Evaluation timing": the default is materialized FRESH, per
// construction, so two constructions do not share one collection. The first
// construction's collection is mutated in the dependency; the second
// construction's is not.
//
// BEFORE the fix: the constructions were REFUSED. AFTER: `4` then `3`.
BEZEL_TEST(xmod_imported_ctor_collection_default_10559,
           imported_collection_default_is_fresh_per_construction) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibCtorDef.C().Bump()).ToString()); "
        "    Console.WriteLine((new LibCtorDef.C().Get()).ToString()); ");
    expectClean(r, 0, std::string("4\n3\n"));
}

// ROW 5 — the INLINE-ARRAY family (§15.1's `[3]int`), which is a DIFFERENT
// lowering from the heap family above: the aggregate is built IN PLACE, in
// the formal's own storage, and needs no heap allocation at all.
//
// BEFORE the fix: the construction was REFUSED. AFTER: `3`.
BEZEL_TEST(xmod_imported_ctor_collection_default_10559,
           imported_inline_array_default_reaches_the_constructor) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibCtorDef.Inline().Get()).ToString()); ");
    expectClean(r, 0, std::string("3\n"));
}

// TWO SHAPES ARE DELIBERATELY NOT COVERED HERE — each is a DIFFERENT
// defect, filed separately, and a row here would pin a shape this commit
// does not fix:
//
//  * an imported GENERIC class's explicit constructor: its default is
//    invisible for ANY shape — a SCALAR one (`n: int := 5`) is refused with
//    the same §22.5/#3082 diagnostic — because the re-parsed
//    `ast::ConstructorDecl` the importer attaches to the imported
//    constructor shadows the wire channel (#10571);
//  * an imported constructor called with an EXPLICIT collection-literal
//    argument (`new C([9, 9])`): the literal does not lower in that
//    position, so the constructor body never runs and the instance is
//    degraded to a default-initialized one (#10573). The SAME construction
//    with the literal bound to a VARIABLE works, so the defect is the
//    literal-in-argument-position, not the argument.
//
// (The "an explicit argument overrides the default" shape — the §22.5
// rule that a supplied argument wins — is therefore NOT covered either:
// the only way to supply the argument is the shape #10573 covers.)

// ROW 6 — the §28.3 ownership half: 200 constructions, each materializing
// its own collection. The importer must own exactly ONE fresh collection per
// construction — a leak is a collection nobody disposed, a double free is one
// disposed twice. (A one-shot leak repro hides under the sanitizer's noise,
// so the loop is 200×.)
//
// BEFORE the fix: the constructions were REFUSED. AFTER: `600` (200 × 3).
BEZEL_TEST(xmod_imported_ctor_collection_default_10559,
           imported_collection_default_is_fresh_and_leak_free_per_construction) {
    JitResult r = runApp(
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      n := n + (new LibCtorDef.C().Get()); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("600\n"));
}

} // namespace bezel::module
