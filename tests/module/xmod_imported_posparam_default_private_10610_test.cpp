// Module — §22.10 / §22.5 / §13.1 / §2.8.2 / #10610: an IMPORTED class's
// §22.10 primary-constructor default that reads a NON-PUBLIC sibling static
// method reaches the importer, and the importing construction observes the
// value the DEFINING module observed.
//
// THE RULE.
//
// §22.5 (v0.361), *Optional parameters and named arguments*, *Permitted
// default-value expressions*, admits a default-value expression that
//   - "call[s] static methods";
//   - "read[s] other static state".
//
// §22.5 *Evaluation timing* makes the default FRESH per call, so such a
// default is NOT a constant: the importer has to LOWER it, not fold it.
// §22.5 *Where a default is evaluated* allows exactly that: the default "is
// evaluated by the callee, or by code generated at the call site against the
// callee's signature, at the implementation's choice".
//
// §13.1 (v0.361), *Levels*, makes `private` visible to "the declaring class
// only" — so the IMPORTED class's own private static member is not part of
// the consumer's SOURCE surface. But §2.8.2 (v0.361), *The artifact
// interface is a semantic requirement*, requires the interface to carry
// "default argument values" and, in its *Definition-site visibility* clause,
// says the interface "must therefore carry whatever internal machinery its
// exported bodies reach; internal declarations so carried do not become
// visible to the consumer's *source* (visibility is unchanged — only the
// instantiation may bind to them)".
//
// THE DEFECT (#10610, MEASURED on the base — two modules, a real `bezelc -c`
// + `bezelc --import lib.o`; the SAME-MODULE twin in the last column):
//
//   | the dependency's primary constructor | imported | same-module twin |
//   |---|---|---|
//   | `class Q(a: int := Counter.Next(), b: int := Q.Priv())` | `1,0` | `1,8` |
//
// So the PUBLIC half of the default (`Counter.Next()`) crossed the boundary
// and the PRIVATE half (`Q.Priv()`) was LOST: the imported construction
// observed a ZERO where the defining module observed 8.
//
// THE ROOT CAUSE. The §22.10 default crosses the boundary as its SOURCE
// TEXT (the #10560 channel) and the importer RE-PARSES that text in a
// synthetic re-declaration of the class
// (`ModuleLoader::buildSyntheticPosParamDefaultSource`). The synthetic
// source declares the class's METHOD STUBS, but the stubs come from the
// class's METADATA, and the metadata carried only the §13 EXPORTED surface
// (`ModuleMetadataBuilder::isExportedMember` drops `private`/`internal`).
// A private static method therefore had NO stub: the name in the re-parsed
// text resolved to nothing, the re-parse did not typecheck, and
// `parseAndAttachPosParamDefault` DECLINED to publish the default (its
// documented failure policy) — the parameter read "no default" and the
// §22.8 step-0 slot kept its calloc ZERO.
//
// THE FIX. The class's non-exported STATIC METHOD signatures cross the wire
// too (signatures ONLY — no body, no ABI change), the SAME carriage #695
// (`includeForCtorBody`) and #1224 (`includeForMethodBody`) already make for
// a generic class's private methods and fields. The importer's re-parse then
// binds the name, the shared remap maps it onto the REAL imported method, and
// the re-parsed default's CALL lowers to the DEFINING module's own
// `bz$<Class>$<method>` symbol — so the DEFINING module evaluates the
// default and the imported construction observes the defining module's value.
//
// The private-member contract is PRESERVED: the consumer's SOURCE still
// cannot NAME the member (§13.1's visibility filter reads the imported
// symbol's own visibility), so the carriage is invisible to the consumer's
// source and only the default's own re-parse binds it.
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

// The dependency: the issue's own repro.
//
//   * `Counter` — a PUBLIC class with a public static method `Next()`
//     (the §22.5 "call static methods" half, which already crossed the
//     boundary) and a private static counter `_n`;
//   * `Q` — a PUBLIC class whose §22.10 primary constructor declares
//     `b: int := Q.Priv()`, where `Priv` is a PRIVATE static method of `Q`
//     itself (the §13.1-private half, which did NOT).
//
// `Priv` ADVANCES a private static counter, so two constructions observe `1`
// then `2`: that is what proves the value comes from the DEFINING module's
// own state (a folded or copied value would answer `1` twice).
const char* kLib =
    "module LibPriv; "
    "public class Counter "
    "  private static _n: int := 0; "
    "  public static method Next(): int "
    "    Counter._n := Counter._n + 1; "
    "    return Counter._n; "
    "  end Next; "
    "end Counter; "
    "public class Q(a: int := Counter.Next(), "
    "               b: int := Q.Priv()) "
    "  private static _k: int := 0; "
    "  private static method Priv(): int "
    "    Q._k := Q._k + 1; "
    "    return Q._k + 7; "
    "  end Priv; "
    "  public method Show(): string "
    "    return a.ToString() + \",\" + b.ToString(); "
    "  end Show; "
    "  public method A(): int "
    "    return a; "
    "  end A; "
    "  public method B(): int "
    "    return b; "
    "  end B; "
    "end Q; ";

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
        "module AppPriv; "
        "import System; "
        "import LibPriv; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibPriv", kLib},
                          ModuleSource{"AppPriv", app}},
                         "AppPriv");
}

// A dependency of the FIX-FORWARD rows: one public class `Q` whose §22.10
// default `a: int := Q.Pub()` names ONLY the public `Pub`, plus a body text
// the row supplies (`extra`) naming an UNRELATED non-exported static method
// whose signature mentions a type the dependency does NOT export.
JitResult runLibApp(const std::string& lib, const std::string& appBody) {
    std::string app =
        "module AppPriv; "
        "import System; "
        "import LibHid; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibHid", lib},
                          ModuleSource{"AppPriv", app}},
                         "AppPriv");
}

} // namespace

// ROW 1 — the issue's own repro: an imported class whose §22.10 primary-
// constructor default reads a PRIVATE static method of the class itself.
//
// The public half (`a` — `Counter.Next()`) and the private half (`b` —
// `Q.Priv()`) are read together, so the row shows that the private half
// joins the public one.
//
// BEFORE the fix: `1,0` — the private default was LOST and the §22.8
// step-0 slot kept its calloc zero. AFTER: `1,8` — the same-module twin's
// values.
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           imported_primary_ctor_default_calls_a_private_static_method) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibPriv.Q()).Show()); ");
    expectClean(r, 0, std::string("1,8\n"));
}

// ROW 2 — §22.5 *Evaluation timing* + §2.8.3 rule 4 ("exactly one copy of
// its static state"): the default is evaluated FRESH per call, in the
// DEFINING module. `Q.Priv()` advances the dependency's OWN private static
// counter, so the two constructions observe `1` then `2` — the same-module
// twin's sequence.
//
// BEFORE the fix: `1,0` then `2,0` — the private default was never
// evaluated at all, so the dependency's counter never advanced. AFTER: `1,8`
// then `2,9`.
//
// (A copied or folded value would answer `8` twice; this row is what pins
// that the value is the DEFINING module's, not a constant the importer
// materialized for itself.)
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           imported_private_static_default_is_fresh_per_construction) {
    JitResult r = runApp(
        "    Console.WriteLine((new LibPriv.Q()).Show()); "
        "    Console.WriteLine((new LibPriv.Q()).Show()); ");
    expectClean(r, 0, std::string("1,8\n2,9\n"));
}

// ROW 3 — the §28.3 ownership half: 200 constructions, each materializing
// its own default. The importer must not leak one default value per
// construction (a leak is a value nobody disposed; a one-shot leak repro
// hides under the sanitizer's noise, so the loop is 200×).
//
// The row reads the PRIVATE default (`Q.B()`), not the public one: the
// private half is the defect's subject, and a row that read only the public
// half would be GREEN on the base (the public default already crossed the
// boundary) and would pin nothing.
//
// BEFORE the fix: every construction observed a ZERO — the private default
// was never evaluated at all — so the row printed `0`. AFTER: the
// same-module twin's sequence `8, 9, …, 207` summed: 21500.
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           imported_private_static_default_is_fresh_and_leak_free) {
    JitResult r = runApp(
        "    var n := 0; "
    "    for var i in 0..<200 do "
    "      var q := new LibPriv.Q(); "
    "      n := n + q.B(); "
    "    end for; "
    "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("21500\n"));
}

// ROW 4 — the PRIVACY boundary control (§13.1 / §2.8.2's *Definition-site
// visibility* clause). The fix carries the private static method's
// SIGNATURE across the boundary so the default's re-parse can bind it; the
// consumer's SOURCE must still be unable to NAME it.
//
// This is the row that keeps the carriage honest: a fix that made the
// private member importable would break §13.1 ("`private` is visible to the
// declaring class only"), and this row is RED under such a fix.
//
// The program is REFUSED at compile time with the §13.1 diagnostic.
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           the_carried_private_static_method_is_not_importable_by_source) {
    JitResult r = runApp(
        "    Console.WriteLine(LibPriv.Q.Priv().ToString()); ");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "is private to type `Q`"));
}

// FIX-FORWARD ROWS (rev-m147's REJECT of d82707f56). The first cut carried
// the signature of EVERY non-exported static method of a class with a
// source-text §22.10 default. A carried stub whose signature names a
// NON-EXPORTED type (an `internal` enum / record) cannot be re-declared by
// the importer: the synthetic re-parse then fails as a whole and the default
// is silently dropped — the importing construction observed 0 where the
// BASE (which carried none of them) observed the right value and the
// same-module twin prints it (§22.5, §22.10, §2.8.2, v0.361). The default
// below names only the PUBLIC `Pub`, so the unrelated private static must
// not reach the wire at all. Each row prints `19` on the base, RED (`0`) on
// d82707f56.

// ROW 5 — an UNRELATED private static whose parameter is an INTERNAL enum.
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           unrelated_private_static_with_internal_enum_signature_keeps_the_default) {
    JitResult r = runLibApp(
        "module LibHid; "
        "internal enum Col Red, Green; end Col; "
        "public class Q(a: int := Q.Pub()) "
        "  public static method Pub(): int return 19; end Pub; "
        "  private static method Unused(c: Col): int return 1; end Unused; "
        "  public method A(): int return a; end A; "
        "end Q; ",
        "    Console.WriteLine((new LibHid.Q()).A().ToString()); ");
    expectClean(r, 0, std::string("19\n"));
}

// ROW 6 — the same with `Array<InternalRecord>` (a hidden type reached
// through a generic argument).
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           unrelated_private_static_with_array_of_internal_record_keeps_the_default) {
    JitResult r = runLibApp(
        "module LibHid; "
        "internal record Hid(X: int) end Hid; "
        "public class Q(a: int := Q.Pub()) "
        "  public static method Pub(): int return 19; end Pub; "
        "  private static method Unused(c: Array<Hid>): int return 1; end Unused; "
        "  public method A(): int return a; end A; "
        "end Q; ",
        "    Console.WriteLine((new LibHid.Q()).A().ToString()); ");
    expectClean(r, 0, std::string("19\n"));
}

// ROW 7 — the default names a PUBLIC `Pub` whose own body reaches a private
// static with an internal-enum signature: the body is never re-parsed by the
// importer, so the private callee needs no stub.
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           public_default_callee_reaching_a_hidden_signature_keeps_the_default) {
    JitResult r = runLibApp(
        "module LibHid; "
        "internal enum Col Red, Green; end Col; "
        "public class Q(a: int := Q.Pub()) "
        "  public static method Pub(): int return Q.Colr(Col.Green); end Pub; "
        "  private static method Colr(c: Col): int return 10; end Colr; "
        "  public method A(): int return a; end A; "
        "end Q; ",
        "    Console.WriteLine((new LibHid.Q()).A().ToString()); ");
    expectClean(r, 0, std::string("10\n"));
}

// ROW 8 — a NAME the default writes that is also a PRIVATE overload with a
// hidden signature: `Q.Foo(1)` binds the public `Foo(long)`, and the
// same-named private `Foo(Col)` must not poison the re-parse.
BEZEL_TEST(xmod_imported_posparam_default_private_10610,
           same_named_private_overload_with_hidden_signature_keeps_the_default) {
    JitResult r = runLibApp(
        "module LibHid; "
        "internal enum Col Red, Green; end Col; "
        "public class Q(a: int := Q.Foo(1)) "
        "  public static method Foo(x: long): int return 100; end Foo; "
        "  private static method Foo(c: Col): int return 7; end Foo; "
        "  public method A(): int return a; end A; "
        "end Q; ",
        "    Console.WriteLine((new LibHid.Q()).A().ToString()); ");
    expectClean(r, 0, std::string("100\n"));
}

} // namespace bezel::module
