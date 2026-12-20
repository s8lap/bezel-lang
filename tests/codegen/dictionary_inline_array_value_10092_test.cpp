// Regression tests for issue #10092 — a `Dictionary<K, [N]T>` whose VALUE is
// an INLINE ARRAY.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §15.1 *Inline arrays* (v0.361): "Inline arrays `[N]T` —
//     value-typed, fixed size set at compile time, stored inline in their
//     enclosing context". An inline array is a VALUE type, and §3.2
//     *Reference vs. value types* lists them: "Records, enums, choices,
//     primitives, inline arrays (`[N]T`, including `[N]T?` and
//     `[N owned]T?`/`[N owned]T`), and the unit type are value types."
//   * stdlib §4.8 `Dictionary<K, V>` (v0.361) declares
//         public method Add(key: K, value: V);
//     with no restriction on V, and §28.11 *Collection element ownership*
//     classifies the VALUE slot by the element category: a value type is a
//     "copies" slot ("copies the value in"), a runtime-managed reference
//     (§28.9: `string`) is a "shared references" slot.
//
// THE DEFECT. The dictionary's value slot is a pointer-sized `void*`. An
// aggregate V (a record, a nullable value type, a choice) is stored BOXED —
// one heap block per value, holding the value's own bytes — and every site
// that stores or loads the slot must agree on that ONE decision. The
// decision was spelled `isStructTy()` on the lowered LLVM type, but an
// INLINE ARRAY lowers to the LLVM ARRAY type `[2 x ptr]`, not a struct, so
// the slot was treated as a SCALAR that fits in a pointer: the store emitted
// `zext [2 x ptr] → i64 → inttoptr` and the load `ptrtoint → trunc → [2 x
// ptr]`, and the IR verifier rejected both:
//
//     ZExt only operates on integer
//       %199 = zext [2 x ptr] %182 to i64
//     Trunc only produces integer
//       %211 = trunc i64 %210 to [2 x ptr]
//     bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// MEASURED on the base (`r30-c1`): the program's own repro below does not
// compile at all.
//
// THE ORACLE. The subject is the VALUE SLOT's encode/decode, so the program
// PRINTS the sum of the keys it stored and read back: the pre-fix compiler
// never produces the program, and a fix that stored the aggregate but read
// it back wrongly would print a different sum. Both rows run the issue's
// 200-iteration repro (a one-shot store cannot hide a per-iteration leak or
// a stale slot).
//
// WHY THE SECOND ROW IS A LEAK ROW. §28.11's slot policy puts a
// runtime-managed reference (§28.9: `string`) in a "shared references" slot, so
// the dictionary holds ONE +1 on each `string` element of the stored array —
// the +1 the source array's own scope end hands over (the source's release is
// suppressed once the array ESCAPES into the dictionary), and the box's
// release drains. Two half-measures leak, one string per stored value each:
//   * a fix that boxes the aggregate but leaves the box's release a plain
//     `free(box)` — the +1 is never given back;
//   * a fix that takes an EXTRA +1 at the store site, on top of the
//     transferred one — the +1 is never given back either. (MEASURED: the
//     second shape leaks 6400 B in 200 objects + 890 B indirect over the
//     repro's 200 iterations.)
// The row asserts LeakSanitizer counted nothing over the 200 iterations.
//
// WHY `runAotChecked` AND NOT `runAot`. The generated code is compiled with
// AddressSanitizer, so the value slot's ownership (the +1 the box holds and
// the release the box's free drains) is checked by the sanitizer and not
// merely observed through the printed sum.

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

// ── rev-m96 FINDING F1: the SAME array stored in TWO slots ──────────────────
// §28.11's value slot COPIES the value in, so EVERY slot owns its own +1 on
// each runtime-managed element of the copied array, and the source local keeps
// its own +1 (its scope-end release stays armed). A single take for the whole
// source is false for a SECOND store of the same array: the two boxes share
// one +1 and the second box's release is a §28.9 over-release — the program
// aborts with "refcount over-release (string) — two releases for one
// reference" (rc=134).
//
// The TWO-DICTS shape: the same array added to two dictionaries.
const char* kTwoDicts =
    "module P;\n"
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

// The sum of the lengths of "x0".."x199": 10 two-char names, 90 three-char
// names, 100 four-char names → 20 + 270 + 400 = 690.
const char* kTwoDictsSum = "690\n";

// The TWO-KEYS shape: the same array added under two keys of ONE dictionary
// (both slots are read back, so the sum is twice the one-slot sum).
const char* kTwoKeys =
    "module P;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var t := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var d := new Dictionary<int, [2]string>();\n"
    "      var a: [2]string := [$\"x{k}\", $\"y{k}\"];\n"
    "      d.Add(1, a);\n"
    "      d.Add(2, a);\n"
    "      for var e in d do\n"
    "        t := t + e.Value[1].Length;\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(t);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Both slots are read back, so the sum is twice 690.
const char* kTwoKeysSum = "1380\n";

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
BEZEL_TEST(dictionary_inline_array_value_10092,
           inline_array_value_slot_round_trips) {
    const JitResult r = runAotChecked(kRepro);
    didNotCrash(r, 0, std::string(kSum));
}

// The same 200-iteration repro, asserting the OWNERSHIP half: the value
// slot's copy of the array SHARES the `string` elements (§28.11's
// "shared references" slot row), so the box holds ONE +1 on each element —
// the one the source array's scope end hands over — and the box's release
// drains it. A fix that boxed the aggregate but left the box's release a
// plain `free(box)` leaks one string per stored value; a fix that took an
// EXTRA +1 at the store site leaks one string per stored value too. Only a
// loop under the sanitizer sees either.
BEZEL_TEST(dictionary_inline_array_value_10092,
           inline_array_value_slot_leaks_nothing_over_200_iterations) {
    const JitResult r = runAotChecked(kRepro);
    assertNoLeak(r);
}

// ── rev-m96 FINDING F1: the SAME array in TWO slots ─────────────────────────
// The value slot COPIES the value in (§28.11), so each slot owns its own +1
// on each runtime-managed element, and the source local keeps its own +1 (its
// scope-end release stays armed). Storing the SAME array twice must therefore
// run, print the right sum, and leak nothing — the pre-fix state ABORTED with
// §28.9's "refcount over-release (string)" (rc=134), so this row is RED
// without the per-store take.
BEZEL_TEST(dictionary_inline_array_value_10092,
           inline_array_value_slot_two_dicts_each_owns_its_copy) {
    const JitResult r = runAotChecked(kTwoDicts);
    didNotCrash(r, 0, std::string(kTwoDictsSum));
    assertNoLeak(r);
}

// The same, under two keys of ONE dictionary.
BEZEL_TEST(dictionary_inline_array_value_10092,
           inline_array_value_slot_two_keys_each_owns_its_copy) {
    const JitResult r = runAotChecked(kTwoKeys);
    didNotCrash(r, 0, std::string(kTwoKeysSum));
    assertNoLeak(r);
}
