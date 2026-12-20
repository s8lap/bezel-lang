// Regression tests for issue #10092 — a `Dictionary<K, [N]T>` whose VALUE is
// an INLINE ARRAY: the value slot must hold the aggregate BOXED, the way it
// holds every other aggregate V.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §15.1 *Inline arrays* (v0.363): an inline array `[N]T` is
//     "value-typed, fixed size set at compile time, stored inline in their
//     enclosing context", and §3.2 *Reference vs. value types* lists them:
//     "Records, enums, choices, primitives, inline arrays (`[N]T`, including
//     `[N]T?` and `[N owned]T?`/`[N owned]T`), and the unit type are value
//     types."
//   * stdlib §4.8 `Dictionary<K, V>` (v0.363) declares
//         public method Add(key: K, value: V);
//     with no restriction on V, so an inline-array V is admitted.
//   * §28.11 *Collection element ownership* classifies the VALUE slot by the
//     element category: a value type is a "copies" slot ("copies the value
//     in"), and a runtime-managed reference (§28.9: `string`) inside it is a
//     "shared references" slot.
//
// THE DEFECT. The dictionary's value slot is a pointer-sized `void*`. An
// aggregate V (a record, a nullable value type, a choice) is stored BOXED —
// one heap block per value, holding the value's own bytes — and every site
// that stores or loads the slot must agree on that ONE decision. The
// decision was spelled `isStructTy()` on the lowered LLVM type, but an
// INLINE ARRAY lowers to the LLVM ARRAY type `[2 x ptr]`, not to a struct, so
// the slot treated the aggregate as a SCALAR that fits in a pointer: the
// store emitted `zext [2 x ptr] → i64 → inttoptr` and the load
// `ptrtoint → trunc → [2 x ptr]`, and the IR verifier rejected both:
//
//     ZExt only operates on integer
//       %199 = zext [2 x ptr] %182 to i64
//     Trunc only produces integer
//       %211 = trunc i64 %210 to [2 x ptr]
//     bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// MEASURED on the base (`r30-c1` @ `0ce036b8a`): the program's own repro
// below does not compile at all.
//
// THE ORACLE. The subject is the VALUE SLOT's encode/decode, so the program
// PRINTS what it read back: the pre-fix compiler never produces the program,
// and a fix that stored the aggregate but read it back wrongly would print a
// different number. Every row runs 200 iterations (a one-shot store cannot
// hide a per-iteration leak or a stale slot).
//
// WHY `runAotChecked` AND NOT `runAot`. The generated code is compiled with
// AddressSanitizer, so the value slot's ownership (the +1 the box holds and
// the release the box's free drains) is CHECKED by the sanitizer and not
// merely observed through the printed sum.
//
// THE ROWS.
//
//   1. the issue's own repro, VERBATIM — the value slot round-trips the
//      aggregate and the sum of the keys read back is 19900;
//   2. the R45 spelling — the value is a LOCAL (`d.Add(1, v)`), which is the
//      spelling the issue's R45 comment names ("the fix for this issue should
//      pin the local-value spelling as well as the original one");
//   3. the leak census over the issue's 200 iterations;
//   4. rev-m96 FINDING F1 — the SAME array stored in TWO slots: §28.11's
//      value slot COPIES the value in, so EVERY slot owns its own +1 on each
//      runtime-managed element and the source keeps its own. A single take for
//      the whole source is false for a SECOND store: the two boxes would
//      share one +1 and the second box's release would be a §28.9
//      over-release ("refcount over-release (string) — two releases for one
//      reference", rc=134).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, VERBATIM (issue #10092's "Repro" block): a
// `Dictionary<int, [2]string>` whose VALUE is an inline array, stored 200
// times and read back through the entry iteration. The sum of the keys
// 0..199 is 19900.
const char* kRepro =
    "module P;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var d := new Dictionary<int, [2]string>();\n"
    "      var a: [2]string := [$\"x{k}\", $\"y{k}\"];\n"
    "      d.Add(k, a);\n"
    "      for var e in d do\n"
    "        t := t + e.Key;\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The sum of the keys 0..199.
const char* kSum = "19900\n";

// ── the R45 spelling: the value is a LOCAL, stored under a literal key ──────
// The issue's R45 comment: "Another spelling (rev-elemown-3, R45):
// `Dictionary<int, [2]string>.Add(1, v)` where `v` is a *local* fails IR
// verification the same way (`zext [2 x ptr] to i64`) … The fix for this
// issue should pin the local-value spelling as well as the original one."
//
// The value is read back through the entry iteration (`e.Value[0]`), so the
// row checks the DECODE as well as the store: the sum is the total length of
// the first element of every stored array — "x0".."x199" is 10 two-character
// names, 90 three-character names and 100 four-character names, so
// 20 + 270 + 400 = 690.
const char* kLocalValue =
    "module P;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var d := new Dictionary<int, [2]string>();\n"
    "      var v: [2]string := [$\"x{k}\", $\"y{k}\"];\n"
    "      d.Add(1, v);\n"
    "      for var e in d do\n"
    "        t := t + e.Value[0].Length;\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The total length of "x0".."x199".
const char* kLocalValueSum = "690\n";

// ── the INDEXER-SET store, with a PRIMITIVE element type ───────────────────
// §28.11's value slot is ONE decision at every store, and the stores are the
// `.Add` / `.TryAdd` call and the indexer-set `d[k] := v`. This row pins the
// indexer-set store — the program stores the SAME array under two keys, once
// through `.Add` and once through the indexer, and reads both back through the
// entry iteration.
//
// The element type is a PRIMITIVE (`[3]int`), so there is no runtime-managed
// element (§28.9) and no ownership half to get wrong: the row decides the
// STORE's encode alone — that the aggregate is boxed and read back byte for
// byte. The sum is the third element of every stored value: each iteration
// stores `[k, k+1, k+2]` under two keys, so it contributes 2 * (k + 2), and
// 2 * (19900 + 400) = 40600.
const char* kIndexerSet =
    "module P;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var d := new Dictionary<int, [3]int>();\n"
    "      var a: [3]int := [k, k + 1, k + 2];\n"
    "      d.Add(k, a);\n"
    "      d[k + 1000] := a;\n"
    "      for var e in d do\n"
    "        t := t + e.Value[2];\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// 2 * (the sum of 0..199 + 2 * 200) = 40600.
const char* kIndexerSetSum = "40600\n";

// ── rev-m96 FINDING F1: the SAME array in TWO slots ─────────────────────────
// §28.11's value slot COPIES the value in, so EVERY slot owns its own +1 on
// each runtime-managed element of the copied array, and the source local keeps
// its own +1 (its scope-end release stays armed). A single take for the whole
// source is false for a SECOND store of the same array: the two boxes would
// share one +1 and the second box's release would be a §28.9 over-release —
// the program aborts with "refcount over-release (string) — two releases for
// one reference" (rc=134).
//
// The TWO-DICTS shape: the same array added to two dictionaries.
const char* kTwoDicts =
    "module P;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var d1 := new Dictionary<int, [2]string>();\n"
    "      var d2 := new Dictionary<int, [2]string>();\n"
    "      var a: [2]string := [$\"x{k}\", $\"y{k}\"];\n"
    "      d1.Add(k, a);\n"
    "      d2.Add(k, a);\n"
    "      for var e in d2 do\n"
    "        t := t + e.Value[0].Length;\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same sum as the local-value row (the same 200 names).
const char* kTwoDictsSum = "690\n";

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
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
//
// The row ALSO requires that the program RAN: a program that never ran (a
// compile failure — the pre-fix state) produces no sanitizer report at all,
// and "no report" must not pass this row as "no leak" — the leak census is
// only meaningful over a run that really happened.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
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

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// spec §15.1 / §3.2 (an inline array is a value type) + stdlib §4.8
// (`Dictionary<K, V>` admits any V) + §28.11 (the value slot copies the
// value in): the program compiles, the value slot round-trips the aggregate,
// and the sum of the keys it read back is 19900.
BEZEL_TEST(dictionary_inline_array_value_slot_10092,
           inline_array_value_slot_round_trips) {
    const JitResult r = runAotChecked(kRepro);
    didNotCrash(r, 0, std::string(kSum));
}

// The R45 spelling: the value is a LOCAL and the key a literal (`d.Add(1,
// v)`), and the value is read back through the entry iteration — so the row
// pins the local-value spelling the issue's R45 comment asks for, and it
// pins the DECODE of the boxed aggregate, not only the store.
BEZEL_TEST(dictionary_inline_array_value_slot_10092,
           inline_array_value_slot_local_value_spelling_round_trips) {
    const JitResult r = runAotChecked(kLocalValue);
    didNotCrash(r, 0, std::string(kLocalValueSum));
}

// The same 200-iteration repro, asserting the OWNERSHIP half: the value
// slot's copy of the array SHARES the `string` elements (§28.11's
// "shared references" slot row), so the box holds ONE +1 on each element —
// the one the store took for the slot — and the box's release drains it. Two
// half-measures leak, one string per stored value each:
//   * a fix that boxes the aggregate but leaves the box's release a plain
//     `free(box)` — the +1 is never given back;
//   * a fix that takes an EXTRA +1 at the store site, on top of the copied
//     one — the +1 is never given back either. (MEASURED: the second shape
//     leaks 6400 B in 200 objects + 890 B indirect over the repro's 200
//     iterations.)
// The row asserts LeakSanitizer counted nothing over the 200 iterations.
BEZEL_TEST(dictionary_inline_array_value_slot_10092,
           inline_array_value_slot_leaks_nothing_over_200_iterations) {
    const JitResult r = runAotChecked(kRepro);
    assertNoLeak(r);
}

// ── the INDEXER-SET store, with a PRIMITIVE element type ───────────────────
// The value slot is ONE decision at every store, and the stores are the
// `.Add` / `.TryAdd` call and the indexer-set `d[k] := v`. The row stores the
// SAME array under two keys — once through `.Add`, once through the indexer —
// and reads both back through the entry iteration. The element type is a
// PRIMITIVE (`[3]int`), so there is no runtime-managed element (§28.9) and no
// ownership half to get wrong: the row decides the STORE's encode alone.
BEZEL_TEST(dictionary_inline_array_value_slot_10092,
           inline_array_value_slot_indexer_set_store_round_trips) {
    const JitResult r = runAotChecked(kIndexerSet);
    didNotCrash(r, 0, std::string(kIndexerSetSum));
}

// ── rev-m96 FINDING F1: the SAME array in TWO slots ─────────────────────────
// The value slot COPIES the value in (§28.11), so each slot owns its own +1
// on each runtime-managed element, and the source local keeps its own +1 (its
// scope-end release stays armed). Storing the SAME array twice must
// therefore run, print the right sum, and leak nothing — without the
// per-store take the two boxes share one +1 and the second box's release
// aborts the program with §28.9's "refcount over-release (string)" (rc=134).
BEZEL_TEST(dictionary_inline_array_value_slot_10092,
           inline_array_value_slot_two_slots_each_owns_its_copy) {
    const JitResult r = runAotChecked(kTwoDicts);
    didNotCrash(r, 0, std::string(kTwoDictsSum));
    assertNoLeak(r);
}
