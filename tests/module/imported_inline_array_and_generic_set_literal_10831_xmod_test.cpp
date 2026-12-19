// Module — #10831 / §15.4 *Collection literals*, §15.1 *Inline arrays*,
// §28.3 *Unbound owned temporaries*, §2.8.2 clause 2 (v0.363): an IMPORTED
// method's INLINE-ARRAY formal and its GENERIC `Set<T>` formal admit a
// collection literal exactly as the one-module call does.
//
// THE RULES.
//   §15.4 (v0.363): "A collection literal has no standalone type. It is
//   well-typed only in a context that provides the target type: a type
//   annotation, or the parameter type of a method call." — and the target
//   types that admit one are a CLOSED list: "an inline array `[N]T`, ...
//   `Array<T>`/`OwningArray<T>`, `Set<T>`/`OwningSet<T>`, `Stack<T>`,
//   `Queue<T>`, `LinkedList<T>`, `Dictionary<K,V>`/`OwningDictionary<K,V>`".
//   §15.1 (v0.363): an inline array `[N]T` is a VALUE type — an aggregate of
//   N elements, with no backing allocation to release.
//   §28.3 (v0.363) *Unbound owned temporaries*: a materialized temporary on
//   the CALLER's side of the call is discharged exactly once.
//   §2.8.2 (v0.361) clause 2: "An external instantiation behaves identically
//   to a same-module instantiation of the same generic at the same arguments."
//
// THE TWO SHAPES (the issue's literal repros).
//   `Q10831.Inl(a: [3]int)` — an inline-array formal; the literal's target
//     type is the `[3]int` aggregate, and §15.4 requires exactly N elements.
//   `Q10831.S<T>(s: Set<T>, y: T)` — a GENERIC formal whose collection type
//     names the METHOD's own type parameter. `T` is inferred to `int` from
//     the second argument, so the literal's target type is `Set<int>`.
//
// THE DEFECTS (MEASURED on the base `r30-c1` @ 56532d8a9, on a REAL
// two-module build — `bezelc -c lib.bzl` then `bezelc --import lib.o
// app.bzl`).
//
//   (a) The inline-array shape COMPILED, printed `7`, and then **SIGSEGVed**
//       (exit 139): the imported channel materialized the aggregate
//       correctly and then registered the §28.3 scope-end disposal through
//       the ONE (slot, TypeRef) → Disposal classifier, which read an
//       inline-array VALUE target as an array-backed HEAP collection and
//       emitted `bz_array_free` on the slot holding the `[3 x i32]`
//       aggregate:
//         AddressSanitizer: SEGV on unknown address 0x000200000011
//           #0 bz_array_drop_all_str_dict_keys(void*, bool)
//           #1 bz_array_free
//
//   (b) The generic `Set<T>` shape was REFUSED by the imported call arm's
//       own error — "a collection literal `[...]` cannot target the imported
//       parameter type here" — while the one-module twin compiles and
//       prints `7`. The callee's own type parameter crosses the boundary as
//       a metadata-built TypeRef with no `astNode` and no `declaration` (the
//       name rides on `importedName`), so the classifier that decides
//       whether a collection is generic-dict-backed did not recognise it,
//       and the set had no materialization path.
//
// THE FIX. Two changes, both in the shared classifiers rather than in the
// imported call arm:
//   * the disposal classifier answers NO free for an inline-array target
//     (§15.1: a value type has no backing to release — the same-module twin
//     registers no disposal for an inline-array literal at all);
//   * the generic-backing classifier recognises the IMPORTED type-parameter
//     placeholder through the one existing predicate for a bare type
//     parameter, so the imported `Set<T>` formal takes the SAME generic-key
//     path the local unspecialized template body takes — which is the path
//     the callee's own body uses (MEASURED: the library's exported symbol
//     reads its `Set<T>` formal through `bz_dict_count`).
//
// THE ROWS. All four are RED on the base (the `src/` files reverted to the
// base, the test binary rebuilt, `--no-results-cache`): row 1 crashed with
// SIGSEGV, rows 2 and 3 were refused at compile time, and row 4 is the
// 200× loop over the same two shapes.
//
// The one-module twins of the rows are NOT gtest rows (lane contract §7: a
// row that is green on the base pins nothing): they travel as
// conformance-corpus candidates in
// /var/tmp/bezel-scratch/r47-m132-10831/probes/corpus-candidates/.
//
// The harness is the shared multi-module one (`runAotModules`,
// `tests/support/aot_support.hpp`, #6379); the build order is derived from
// the modules' own `import` declarations.

#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

namespace bezel::module {

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The dependency. `Inl` is the issue's INLINE-ARRAY shape; `S` is its
// GENERIC `Set<T>` shape (the same shape the corpus candidate `s15_4_9006`
// records); `C` is the same generic shape with the CALLEE reading the set
// through `Count`, so a row observes that the object the importer builds is
// the one the callee expects.
const char* kLib =
    "module L10831; "
    "public static class Q10831 "
    "  public static method Inl(a: [3]int): int "
    "    return 7; "
    "  end Inl; "
    "  public static method S<T>(s: Set<T>, y: T): int "
    "    return 7; "
    "  end S; "
    "  public static method C<T>(s: Set<T>, y: T): int "
    "    return s.Count; "
    "  end C; "
    "end Q10831;";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10831; "
        "import System; "
        "import L10831; "
        "public class Program10831 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10831;";
    return runAotModules({ModuleSource{"L10831", kLib},
                          ModuleSource{"M10831", mainSrc}},
                         "M10831");
}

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
// This is the §28.3 half of the fix: the imported channel materializes the
// literal on the CALLER's side of the call, so the importing module owns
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

}  // namespace

// ROW 1 — the issue's INLINE-ARRAY repro: an imported `[3]int` formal
// receiving `[1, 2, 3]`. §15.4 admits the literal at an inline-array target
// and requires exactly N elements; §15.1 makes the target a value type.
//
// BEFORE the fix: printed `7` and then crashed — "AddressSanitizer: SEGV on
// unknown address 0x000200000011 … bz_array_free" — exit 139. AFTER: `7`,
// exit 0.
BEZEL_TEST(xmod_imported_inline_array_and_generic_set_literal_10831,
           an_imported_inline_array_formal_admits_a_collection_literal_and_runs) {
    JitResult r = runMain(
        "    Console.WriteLine(Q10831.Inl([1, 2, 3])); ");
    expectClean(r, 0, std::string("7\n"));
}

// ROW 2 — the issue's GENERIC `Set<T>` repro: an imported generic method's
// `Set<T>` formal receiving `[1]`, with `T` inferred to `int` from the
// second argument.
//
// BEFORE the fix: REFUSED — "a collection literal `[...]` cannot target the
// imported parameter type here". AFTER: `7`, exit 0.
BEZEL_TEST(xmod_imported_inline_array_and_generic_set_literal_10831,
           an_imported_generic_set_formal_admits_a_collection_literal_and_runs) {
    JitResult r = runMain(
        "    Console.WriteLine(Q10831.S([1], 2)); ");
    expectClean(r, 0, std::string("7\n"));
}

// ROW 3 — the same generic shape, with the CALLEE reading the set. The
// imported callee's own `Set<T>` formal is the generic-dict-backed set
// (MEASURED: the library's exported symbol reads it through
// `bz_dict_count`), so the object the importer builds must be that one: the
// callee counts three elements.
//
// BEFORE the fix: REFUSED (the same codegen-arm error). AFTER: `3`, exit 0.
BEZEL_TEST(xmod_imported_inline_array_and_generic_set_literal_10831,
           the_imported_callee_reads_the_generic_set_the_importer_built) {
    JitResult r = runMain(
        "    Console.WriteLine(Q10831.C([1, 2, 3], 2)); ");
    expectClean(r, 0, std::string("3\n"));
}

// ROW 4 — the §28.3 ownership half, over both shapes: 200 calls, each
// materializing its own literal on the caller's side. The importer owns
// exactly ONE collection per call — a leak is a collection nobody disposed, a
// double free is one disposed twice — and the inline-array aggregate has no
// backing to free at all. (A one-shot leak repro hides under the sanitizer's
// noise, so the loop is 200×.)
//
// BEFORE the fix: the program crashed (row 1's SIGSEGV) and was refused
// (row 2's error). AFTER: `2800` (200 × (7 + 7)), exit 0, no leak.
BEZEL_TEST(xmod_imported_inline_array_and_generic_set_literal_10831,
           the_imported_literals_are_discharged_exactly_once_per_call) {
    JitResult r = runMain(
        "    var n := 0; "
        "    for var i in 0..<200 do "
        "      n := n + Q10831.Inl([1, 2, 3]); "
        "      n := n + Q10831.S([1], 2); "
        "    end for; "
        "    Console.WriteLine(n.ToString()); ");
    expectClean(r, 0, std::string("2800\n"));
}

}  // namespace bezel::module
