// Module — §22.5 / §2.8.2 / #10571: an IMPORTED GENERIC class's explicit
// CONSTRUCTOR can omit a defaulted parameter, and the default the dependency's
// metadata carried is the value the construction observes.
//
// THE RULE.
//
// §22.5 (v0.361), *Optional parameters and named arguments*: a parameter may
// declare a default, and the default "is evaluated by the callee, or by code
// generated at the call site against the callee's signature, at the
// implementation's choice" — and "each call that omits a parameter
// materializes the default expression's value fresh, per call".
//
// §2.8.2 (v0.361), *Library import*: a module boundary must not change what a
// program means. The non-generic twin of every shape below was already
// admitted; the generic one was refused.
//
// THE DEFECT (#10571, MEASURED on the base `r30-c1` @ `9582973cf`, two
// modules, a real `bezelc -c` + `bezelc --import lib.o`): the imported
// construction was REFUSED —
//
//   main.bzl:6:24: `new Gen`: parameter `n` of an imported constructor declares
//   a default the dependency's metadata did not carry as a compile-time value,
//   so it cannot be materialized here — pass the argument explicitly
//   (§22.5, #3082)
//
// exit 1, where the same-module twin printed `5`.
//
// THE ROOT CAUSE. The importer attaches a RE-PARSED `ast::ConstructorDecl` to
// an imported generic class's constructor (`ModuleLoader.cpp`:
// `importedCs->decl = parsedCd;`), and that re-parse reads the exporter's
// VERBATIM constructor declaration text — which DOES carry the `:= Expr`
// default. So the re-parsed `ast::Param`s declare a default of their own,
// and the two-source accessors answered from the RE-PARSE and never reached
// the wire channel:
//
//   * `sema::formalParamHasDefault(cs, pos)` answered "no default" whenever
//     the `ast::Param` had no `defaultValue` — which, for a re-parsed
//     declaration, it never does — so the arity check demanded the argument;
//   * `sema::formalParamDefaultText(cs, pos)` returned "" as soon as an
//     `ast::Param` existed, so the wire channel (`ParameterSymbol::defaultText`,
//     which DOES carry the default) was never read.
//
// The same shadowing reached the §22.5 METHOD-parameter channel whenever the
// #783 reconstruction gate attached a re-parsed `ast::MethodDecl` to an
// imported generic class's method — which it does.
//
// THE FIX. The WIRE source answers first. `ParameterSymbol::defaultText` is
// written in exactly two places, both in the module loader, so a LOCAL
// formal's symbol carries no text and the wire source answers "" for it —
// the same answer the local arm gave — while an IMPORTED formal's symbol
// carries the exporter's rendered default, which is the channel the
// importer's own lowering reads.
//
// ⚠ Every row is RED on the base. The SAME-MODULE twins of these programs
// (green on the base — they are what the imported programs must agree with)
// are conformance-corpus candidates, not gtest rows (lane contract §7).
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

// The dependency: an IMPORTED GENERIC class with an EXPLICIT constructor
// whose parameter declares a default — a SCALAR one (`n: int := 5`) and, on a
// second generic class, a COLLECTION-LITERAL one (§15.4: a collection literal
// has no standalone type, so the parameter's declared type is its target
// type) — plus a METHOD whose parameter declares a default.
//
// The non-generic twin of each shape was already admitted on the base, so it
// is a conformance-corpus candidate, not a row (lane contract §7).
const char* kLib =
    "module LibGen; "
    "public class Gen<T> "
    "  private _n: int; "
    "  public constructor(n: int := 5) "
    "    _n := n; "
    "  end constructor; "
    "  public method Get(): int "
    "    return _n; "
    "  end Get; "
    "  public method M(n: int := 7): int "
    "    return n; "
    "  end M; "
    "end Gen; "
    "public class GArr<T> "
    "  private _xs: Array<int>; "
    "  public constructor(xs: Array<int> := [1, 2, 3]) "
    "    _xs := xs; "
    "  end constructor; "
    "  public method Count(): int "
    "    return _xs.Count; "
    "  end Count; "
    "  public method Bump(): int "
    "    _xs.Add(99); "
    "    return _xs.Count; "
    "  end Bump; "
    "end GArr; ";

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
        "module AppGen; "
        "import System; "
        "import LibGen; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibGen", kLib},
                          ModuleSource{"AppGen", app}},
                         "AppGen");
}

} // namespace

// ROW 1 — the issue's own repro: an imported GENERIC class's explicit
// constructor, with the defaulted parameter OMITTED. §22.5 materializes the
// default fresh at the construction site.
//
// BEFORE the fix: the construction was REFUSED ("declares a default the
// dependency's metadata did not carry as a compile-time value"). AFTER: `5`.
BEZEL_TEST(xmod_imported_generic_ctor_default_10571,
           imported_generic_ctor_scalar_default_reaches_the_construction) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibGen.Gen<int>().Get()).ToString()); ");
    expectClean(r, 0, std::string("5\n"));
}

// ROW 2 — the COLLECTION-LITERAL default on the same channel. §15.4 makes the
// parameter's declared type the literal's target type, and the importer
// LOWERs the re-parsed literal against it.
//
// BEFORE the fix: the construction was REFUSED. AFTER: `3`.
BEZEL_TEST(xmod_imported_generic_ctor_default_10571,
           imported_generic_ctor_collection_default_reaches_the_construction) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibGen.GArr<int>().Count()).ToString()); ");
    expectClean(r, 0, std::string("3\n"));
}

// ROW 3 — §22.5 "Evaluation timing": the default is materialized FRESH, per
// construction, so two constructions do not share one collection. The first
// construction's collection is mutated in the dependency; the second
// construction's is not.
//
// BEFORE the fix: the constructions were REFUSED. AFTER: `4` then `3`.
BEZEL_TEST(xmod_imported_generic_ctor_default_10571,
           imported_generic_collection_default_is_fresh_per_construction) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibGen.GArr<int>().Bump()).ToString()); "
        "    Console.WriteLine((new LibGen.GArr<int>().Count()).ToString()); ");
    expectClean(r, 0, std::string("4\n3\n"));
}

// ROW 4 — the §28.3 ownership half: 200 constructions, each materializing
// its own collection. The importer must own exactly ONE fresh collection per
// construction — a leak is a collection nobody disposed, a double free is one
// disposed twice. (A one-shot leak repro hides under the sanitizer's noise,
// so the loop is 200×.)
//
// BEFORE the fix: the constructions were REFUSED. AFTER: `600` (200 × 3).
BEZEL_TEST(xmod_imported_generic_ctor_default_10571,
           imported_generic_collection_default_is_fresh_and_leak_free) {
    JitResult r = runApp(
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      n := n + (new LibGen.GArr<int>().Count()); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("600\n"));
}

// A SHAPE DELIBERATELY NOT COVERED HERE — it is GREEN on the base, so a row
// here would pin nothing (lane contract §7):
//
//  * the §22.5 METHOD-parameter channel on the same class. The issue calls it
//    out ("the METHOD-parameter channel has the same shape, but it is not
//    always visible: an imported generic class's method keeps `ms->decl ==
//    nullptr` unless the #783 reconstruction gate attaches a re-parsed
//    `ast::MethodDecl`, so the same shadowing appears or not depending on the
//    body"). MEASURED on the base: an imported generic class's method that
//    OMITS a defaulted parameter is ADMITTED — `g.M()` printed `7` and
//    `b.A()` printed `3` on the base — so the shadowing is not observable
//    there. The accessors are nevertheless fixed on BOTH channels (the wire
//    source answers first), because the METHOD channel's shadowing is the
//    same root cause and the fix must not leave one channel behind.


} // namespace bezel::module
