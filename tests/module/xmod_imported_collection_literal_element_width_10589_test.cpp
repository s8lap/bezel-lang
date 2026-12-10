// Module — §15.4 / §22.5 / §5.1 / #10589: an IMPORTED collection-literal
// DEFAULT's ELEMENTS are lowered at the formal's ELEMENT type, so the
// importing module observes the values the defining module observed.
//
// THE RULE.
//
// §15.4 (v0.361), *Collection literals*: "A collection literal has no
// standalone type. It is well-typed only in a context that provides the
// target type" — and a §22.5 default value is one of those contexts, so the
// PARAMETER's declared type is the literal's target type.
//
// §22.5 (v0.361), *Optional parameters and named arguments*, makes a
// default FRESH per call, so the default is LOWERED at the call site against
// the callee's signature ("by code generated at the call site against the
// callee's signature", *Where a default is evaluated*).
//
// §5.1 (v0.361), *Implicit conversions*, is the table that converts an
// element to the target element type — and its conversions act on a value
// that is ALREADY at the source width.
//
// THE DEFECT (#10589; MEASURED, two modules, a real `bezelc -c` +
// `bezelc --import lib.o`; the SAME-MODULE twin in the last column):
//
//   | the dependency's default | imported | same-module twin |
//   |---|---|---|
//   | `Array<long> := [5000000000L]` | 705032704 | 5000000000 |
//   | `Array<float> := [1.5f, 2.25f]` | 0 | 3.75 |
//   | `Array<decimal> := [1.5m, 2.25m]` | garbage | 3.75 |
//   | `Dictionary<string, long> := ["a": 5000000000L]` | 705032704 | 5000000000 |
//   | `[2]long := [5000000000L, 1L]` | 705032704 | 5000000000 |
//
// THE ROOT CAUSE. An imported default crosses the module boundary as TEXT and
// is RE-PARSED by the module loader; nothing types the re-parsed elements, so
// `lowerExpr` falls back to its defaults — i32 for an integer literal and
// double for a float one — and TRUNCATES the value before the §5.1
// conversion to the target element type ever sees it: `5000000000L` became
// the i32 `705032704`, and a §4.4 `decimal` literal was parsed as a double
// and stored into the decimal aggregate's bits.
//
// THE FIX. The element is lowered AT the target element type — the type
// §15.4's target context provides — through the ONE helper that decides a
// literal's width (`Emitter::lowerCollectionLiteralElement`). A LOCAL
// element is untouched: sema already typed it, and the same-module path's
// own §5.1 conversion stays the authority there.
//
// ⚠ Every row is RED on the base. The SAME-MODULE twin of each program
// (green on the base — it is what the imported program must agree with) is a
// conformance-corpus candidate, not a gtest row (lane contract §7).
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

// The dependency: ONE class per §22.5 channel, each declaring the same five
// collection-literal defaults — the shapes whose ELEMENT type is wider than
// the literal's own default width.
//
//   * `M` — the §22.5 METHOD-parameter channel;
//   * `K` — the explicit-CONSTRUCTOR channel;
//   * `P` — the §22.10 PRIMARY-CONSTRUCTOR channel.
//
// The element shapes are the ones §5.1's table decides:
//
//   * `Array<long> := [5000000000L]` — an integer literal wider than `int`;
//   * `Array<long> := [-5000000000L]` — the same, negated (§6.1);
//   * `Array<float> := [1.5f, 2.25f]` — a §4.3 `float` literal;
//   * `Array<decimal> := [1.5m, 2.25m]` — a §4.4 `decimal` literal;
//   * `Dictionary<string, long> := ["a": 5000000000L]` — the VALUE slot;
//   * `[2]long := [5000000000L, 1L]` — a §15.1 INLINE-array target.
const char* kLib =
    "module LibDef; "
    "public class M "
    "  public method L(xs: Array<long> := [5000000000L]): long "
    "    return xs[0]; "
    "  end L; "
    "  public method N(xs: Array<long> := [-5000000000L]): long "
    "    return xs[0]; "
    "  end N; "
    "  public method F(xs: Array<float> := [1.5f, 2.25f]): float "
    "    return xs[0] + xs[1]; "
    "  end F; "
    "  public method D(xs: Array<decimal> := [1.5m, 2.25m]): decimal "
    "    return xs[0] + xs[1]; "
    "  end D; "
    "  public method V(d: Dictionary<string, long> := [\"a\": 5000000000L]): long "
    "    return d[\"a\"]; "
    "  end V; "
    "  public method I(xs: [2]long := [5000000000L, 1L]): long "
    "    return xs[0]; "
    "  end I; "
    "end M; "
    "public class K "
    "  public L: long := 0L; "
    "  public N: long := 0L; "
    "  public F: float := 0.0f; "
    "  public D: decimal := 0.0m; "
    "  public V: long := 0L; "
    "  public I: long := 0L; "
    "  public constructor(xs: Array<long> := [5000000000L], "
    "                     ns: Array<long> := [-5000000000L], "
    "                     fs: Array<float> := [1.5f, 2.25f], "
    "                     ds: Array<decimal> := [1.5m, 2.25m], "
    "                     vs: Dictionary<string, long> := [\"a\": 5000000000L], "
    "                     ins: [2]long := [5000000000L, 1L]) "
    "    L := xs[0]; "
    "    N := ns[0]; "
    "    F := fs[0] + fs[1]; "
    "    D := ds[0] + ds[1]; "
    "    V := vs[\"a\"]; "
    "    I := ins[0]; "
    "  end constructor; "
    "end K; "
    "public class P(xs: Array<long> := [5000000000L], "
    "                ns: Array<long> := [-5000000000L], "
    "                fs: Array<float> := [1.5f, 2.25f], "
    "                ds: Array<decimal> := [1.5m, 2.25m], "
    "                vs: Dictionary<string, long> := [\"a\": 5000000000L], "
    "                ins: [2]long := [5000000000L, 1L]) "
    "  public method L(): long "
    "    return xs[0]; "
    "  end L; "
    "  public method N(): long "
    "    return ns[0]; "
    "  end N; "
    "  public method F(): float "
    "    return fs[0] + fs[1]; "
    "  end F; "
    "  public method D(): decimal "
    "    return ds[0] + ds[1]; "
    "  end D; "
    "  public method V(): long "
    "    return vs[\"a\"]; "
    "  end V; "
    "  public method I(): long "
    "    return ins[0]; "
    "  end I; "
    "end P; ";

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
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

// ---------------------------------------------------------------------------
// fix-forward #10589 (§4.2 / §4.3 / §5.1 / §15.4 / §22.5, v0.361): a
// CROSS-CATEGORY or WIDER-FLOAT element.
//
// The first #10589 fix lowered an imported element AT the target type only
// for a SAME-CATEGORY pair and left every other pair to `lowerExpr`, which
// truncated it exactly as before. The method and explicit-constructor
// channels had REJECTED these programs; after #10554 / #10559 they compiled,
// and printed the truncation (MEASURED, rev-m96-ff1, against the same-module
// twin): `Array<double> := [5000000000L]` read 705032704, `[4000000000U]`
// read -294967296, `[0.1f]` read 0.1 (the digits parsed straight at double —
// §4.3: a literal "denotes the nearest representable value of its type", and
// `f` makes that type `float`), `[16777217.0f]` read 16777217.
//
// The rule now: the literal is lowered at ITS OWN type (its suffix, §4.2 /
// §4.3) and §5.1's implicit conversion takes it to the element type — what
// the same-module path does. The expected text below is the SAME-MODULE
// twin's output (the twin is a conformance-corpus candidate).
//
// Element shapes, one per method / constructor parameter:
//   * `Array<double> := [5000000000L]`    — long → double;
//   * `Array<double> := [4000000000U]`    — uint → double (UNSIGNED source);
//   * `Array<double> := [18446744073709551615UL]` — ulong → double (method);
//   * `Array<float> := [5000000000L]`     — long → float;
//   * `Array<decimal> := [5000000000L]`   — long → decimal;
//   * `Array<double> := [0.1f]`, `[16777217.0f]` — float → double;
//   * `Dictionary<string, double> := ["a": 5000000000L]` — the VALUE slot;
//   * `Array<double> := [-5000000000L]`   — the FOLDED negative (the wire
//     text is the unsuffixed "-5000000000");
//   * `[2]double := [5000000000L, 0.1f]`  — the §15.1 INLINE-array target.
//     Its expected value (5000000000.1) is §5.1's, NOT the twin's: the
//     same-module LOCAL inline-array path stores the raw bits (#10620).
const char* kLibX =
    "module LibXDef; "
    "import System; "
    "public class XM "
    "  public method D(xs: Array<double> := [5000000000L]): double "
    "    return xs[0]; "
    "  end D; "
    "  public method U(xs: Array<double> := [4000000000U]): double "
    "    return xs[0]; "
    "  end U; "
    "  public method W(xs: Array<double> := [18446744073709551615UL]): double "
    "    return xs[0]; "
    "  end W; "
    "  public method F(xs: Array<float> := [5000000000L]): float "
    "    return xs[0]; "
    "  end F; "
    "  public method C(xs: Array<decimal> := [5000000000L]): decimal "
    "    return xs[0]; "
    "  end C; "
    "  public method G(xs: Array<double> := [0.1f]): double "
    "    return xs[0]; "
    "  end G; "
    "  public method H(xs: Array<double> := [16777217.0f]): double "
    "    return xs[0]; "
    "  end H; "
    "  public method V(d: Dictionary<string, double> := [\"a\": 5000000000L]): double "
    "    return d[\"a\"]; "
    "  end V; "
    "  public method N(xs: Array<double> := [-5000000000L]): double "
    "    return xs[0]; "
    "  end N; "
    "  public method I(xs: [2]double := [5000000000L, 0.1f]): double "
    "    return xs[0] + xs[1]; "
    "  end I; "
    "end XM; "
    "public class XK "
    "  public constructor(d: Array<double> := [5000000000L], "
    "                     u: Array<double> := [4000000000U], "
    "                     f: Array<float> := [5000000000L], "
    "                     c: Array<decimal> := [5000000000L], "
    "                     g: Array<double> := [0.1f], "
    "                     h: Array<double> := [16777217.0f], "
    "                     v: Dictionary<string, double> := [\"a\": 5000000000L], "
    "                     n: Array<double> := [-5000000000L], "
    "                     i: [2]double := [5000000000L, 0.1f]) "
    "    Console.WriteLine(d[0].ToString()); "
    "    Console.WriteLine(u[0].ToString()); "
    "    Console.WriteLine(f[0].ToString()); "
    "    Console.WriteLine(c[0].ToString()); "
    "    Console.WriteLine(g[0].ToString()); "
    "    Console.WriteLine(h[0].ToString()); "
    "    Console.WriteLine(v[\"a\"].ToString()); "
    "    Console.WriteLine(n[0].ToString()); "
    "    Console.WriteLine((i[0] + i[1]).ToString()); "
    "  end constructor; "
    "end XK; "
    "public class XP(d: Array<double> := [5000000000L], "
    "                u: Array<double> := [4000000000U], "
    "                f: Array<float> := [5000000000L], "
    "                c: Array<decimal> := [5000000000L], "
    "                g: Array<double> := [0.1f], "
    "                h: Array<double> := [16777217.0f], "
    "                v: Dictionary<string, double> := [\"a\": 5000000000L], "
    "                n: Array<double> := [-5000000000L], "
    "                i: [2]double := [5000000000L, 0.1f]) "
    "  public method Show() "
    "    Console.WriteLine(d[0].ToString()); "
    "    Console.WriteLine(u[0].ToString()); "
    "    Console.WriteLine(f[0].ToString()); "
    "    Console.WriteLine(c[0].ToString()); "
    "    Console.WriteLine(g[0].ToString()); "
    "    Console.WriteLine(h[0].ToString()); "
    "    Console.WriteLine(v[\"a\"].ToString()); "
    "    Console.WriteLine(n[0].ToString()); "
    "    Console.WriteLine((i[0] + i[1]).ToString()); "
    "  end Show; "
    "end XP; ";

JitResult runAppX(const std::string& appBody) {
    std::string app =
        "module AppXDef; "
        "import System; "
        "import LibXDef; "
        "public class Program "
        "  public static method Main(): int " + appBody +
        "    return 0; "
        "  end Main; "
        "end Program; ";
    return runAotModules({ModuleSource{"LibXDef", kLibX},
                          ModuleSource{"AppXDef", app}},
                         "AppXDef");
}

} // namespace

// ROW 1 — the §22.5 METHOD-parameter channel: the default's elements are
// lowered at the METHOD PARAMETER's element type (§15.4), so the importing
// call observes the values the defining module observed.
//
// BEFORE the fix: `705032704` (the i32 truncation of 5000000000), `0` (the
// float pair), garbage (the decimal pair), `705032704` (the dictionary's
// value slot) and `705032704` (the inline array). AFTER: the same-module
// twin's values.
BEZEL_TEST(xmod_imported_collection_literal_element_width_10589,
           imported_method_default_elements_carry_their_own_width) {
    JitResult r = runApp(
        "    var m := new LibDef.M(); "
        "    Console.WriteLine(m.L().ToString()); "
        "    Console.WriteLine(m.N().ToString()); "
        "    Console.WriteLine(m.F().ToString()); "
        "    Console.WriteLine(m.D().ToString()); "
        "    Console.WriteLine(m.V().ToString()); "
        "    Console.WriteLine(m.I().ToString()); ");
    expectClean(r, 0, std::string("5000000000\n-5000000000\n3.75\n3.75\n"
                                   "5000000000\n5000000000\n"));
}

// ROW 2 — the EXPLICIT-CONSTRUCTOR channel: the same §22.5 default on a
// constructor parameter, materialized against the constructor formal's
// element type.
//
// BEFORE the fix: the same wrong values as row 1. AFTER: the same-module
// twin's values.
BEZEL_TEST(xmod_imported_collection_literal_element_width_10589,
           imported_ctor_default_elements_carry_their_own_width) {
    JitResult r = runApp(
        "    var k := new LibDef.K(); "
        "    Console.WriteLine(k.L.ToString()); "
        "    Console.WriteLine(k.N.ToString()); "
        "    Console.WriteLine(k.F.ToString()); "
        "    Console.WriteLine(k.D.ToString()); "
        "    Console.WriteLine(k.V.ToString()); "
        "    Console.WriteLine(k.I.ToString()); ");
    expectClean(r, 0, std::string("5000000000\n-5000000000\n3.75\n3.75\n"
                                   "5000000000\n5000000000\n"));
}

// ROW 3 — the §22.10 PRIMARY-CONSTRUCTOR channel: the same §22.5 default on
// a primary-constructor parameter, materialized against that parameter's
// element type.
//
// BEFORE the fix: the same wrong values as row 1. AFTER: the same-module
// twin's values.
BEZEL_TEST(xmod_imported_collection_literal_element_width_10589,
           imported_primary_ctor_default_elements_carry_their_own_width) {
    JitResult r = runApp(
        "    var p := new LibDef.P(); "
        "    Console.WriteLine(p.L().ToString()); "
        "    Console.WriteLine(p.N().ToString()); "
        "    Console.WriteLine(p.F().ToString()); "
        "    Console.WriteLine(p.D().ToString()); "
        "    Console.WriteLine(p.V().ToString()); "
        "    Console.WriteLine(p.I().ToString()); ");
    expectClean(r, 0, std::string("5000000000\n-5000000000\n3.75\n3.75\n"
                                   "5000000000\n5000000000\n"));
}

// ROW 4 — the §28.3 ownership half: 200 calls, each materializing its own
// collection. The importer must own exactly ONE fresh collection per call —
// a leak is a collection nobody disposed, a double free is one disposed
// twice. (A one-shot leak repro hides under the sanitizer's noise, so the
// loop is 200×.)
//
// BEFORE the fix: the calls observed the truncated element. AFTER: `1000000000000`
// (200 × 5000000000).
BEZEL_TEST(xmod_imported_collection_literal_element_width_10589,
           imported_default_elements_are_fresh_and_leak_free_per_call) {
    JitResult r = runApp(
        "    var m := new LibDef.M(); "
        "    var n: long := 0L; "
        "    for var i in 0..<200 do "
        "      n := n + m.L(); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("1000000000000\n"));
}

// ROW 5 — fix-forward #10589, the METHOD channel: each cross-category /
// wider-float default observes the same-module twin's value.
//
// BEFORE: 705032704, -294967296, …, 0.1, 16777217 (the truncations above).
BEZEL_TEST(xmod_imported_collection_literal_element_width_10589,
           imported_method_cross_category_elements_convert_from_their_own_type) {
    JitResult r = runAppX(
        "    var m := new LibXDef.XM(); "
        "    Console.WriteLine(m.D().ToString()); "
        "    Console.WriteLine(m.U().ToString()); "
        "    Console.WriteLine(m.W().ToString()); "
        "    Console.WriteLine(m.F().ToString()); "
        "    Console.WriteLine(m.C().ToString()); "
        "    Console.WriteLine(m.G().ToString()); "
        "    Console.WriteLine(m.H().ToString()); "
        "    Console.WriteLine(m.V().ToString()); "
        "    Console.WriteLine(m.N().ToString()); "
        "    Console.WriteLine(m.I().ToString()); ");
    expectClean(r, 0, std::string("5e+09\n4e+09\n18446744073709552000\n5e+09\n5000000000\n"
                                   "0.10000000149011612\n16777216\n5e+09\n-5e+09\n"
                                   "5000000000.1\n"));
}

// ROW 6 — fix-forward #10589, the EXPLICIT-CONSTRUCTOR channel: the same
// shapes as constructor-parameter defaults (the constructor body prints).
BEZEL_TEST(xmod_imported_collection_literal_element_width_10589,
           imported_ctor_cross_category_elements_convert_from_their_own_type) {
    JitResult r = runAppX("    var k := new LibXDef.XK(); ");
    expectClean(r, 0, std::string("5e+09\n4e+09\n5e+09\n5000000000\n"
                                   "0.10000000149011612\n16777216\n5e+09\n-5e+09\n"
                                   "5000000000.1\n"));
}

// ROW 7 — fix-forward #10589, the §22.10 PRIMARY-CONSTRUCTOR channel: the
// same shapes as primary-constructor defaults. This channel printed the
// truncations on r30-c1 already (the #10536 path), not only after #10554.
BEZEL_TEST(xmod_imported_collection_literal_element_width_10589,
           imported_primary_ctor_cross_category_elements_convert_from_their_own_type) {
    JitResult r = runAppX("    (new LibXDef.XP()).Show(); ");
    expectClean(r, 0, std::string("5e+09\n4e+09\n5e+09\n5000000000\n"
                                   "0.10000000149011612\n16777216\n5e+09\n-5e+09\n"
                                   "5000000000.1\n"));
}

} // namespace bezel::module
