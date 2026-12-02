// Spec-derived regression test for issue #10196 — the TRUE entry form over a
// `Dictionary` whose KEY type is ITSELF an entry
// (`Dictionary<DictionaryEntry<K2, V2>, V>`) was REFUSED by the front end,
// so the program never reached the lowering that stdlib §4.8 prescribes.
//
// THE SPEC.
//
// stdlib §4.8 (v0.361, verbatim):
//
//   "public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>
//      public constructor();
//      public method Add(key: K, value: V);
//      public method Contains(key: K): bool;
//      public method Remove(key: K): bool;
//      …
//    end Dictionary;"
//
// and stdlib §4.8's entry-shaped paragraph:
//
//   "The entry-shaped `ICollection<DictionaryEntry<K, V>>` forms (reachable
//    per §1's elision rule) behave as follows: `Add(entry)` is
//    `Add(entry.Key, entry.Value)` — `ArgumentException` on a present key;
//    `Contains(entry)` is `true` iff the key is present **and** the stored
//    value equals `entry.Value` under the type's standard equality;
//    `Remove(entry)` removes only when both match, else returns `false` with
//    no change."
//
// The entry-shaped members' parameter is the RECEIVER'S OWN ELEMENT TYPE
// `DictionaryEntry<K, V>` — NOT the KEY. Over a
// `Dictionary<DictionaryEntry<int, int>, string>` that element type is
// `DictionaryEntry<DictionaryEntry<int, int>, string>`, a RECORD; the front
// end typed the position against the KEY and refused the operand with §5.1's
// record→other-record row (MEASURED on the base `r30-c1` = f7812890a:
//
//   "the argument to `Dictionary<T>.Contains` has a type that is not
//    implicitly convertible to the target type (§5.1)"
//
// ), so these programs never compiled and never ran.
//
// The SEMANTIC half of the fix (the one-argument `Add` of a KEY is now
// refused) is in tests/sema/dictionary_entry_keyed_by_entry_10196_test.cpp.
//
// ORACLE. Every row below asserts on the program's OBSERVED OUTPUT — the
// values stdlib §4.8's rule decides — not merely on "it compiled". The
// §4.8 rule has TWO halves ("the key is present AND the stored value equals
// `entry.Value`"), and the rows separate them.
//
// ⚠ THE LOOP ROW. 200 iterations of the probe over a table whose VALUE is a
// RUNTIME-PRODUCED string (an interpolated string is a fresh allocation; a
// literal is an immortal sentinel, so a literal could not tell a balanced
// reference count from an unbalanced one) under the strict LSan oracle.
//
// Cite: spec §5.1, §17.5, stdlib §4.8, stdlib §4.1, stdlib §1, v0.361.

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"  // runAot, runAotChecked
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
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

// A CONTROL row: the program RUNS to completion, prints `expected` and exits
// with `exitCode`, under the strict LSan oracle, with no sanitizer report
// and no runtime over-release.
void expectRunsCleanExact(const std::string& program, int exitCode,
                          const std::string& expected) {
    JitResult r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// The receiver of the issue's repro: a dictionary whose KEY type is itself an
// entry. `d` supplies the entries that become `k`'s keys; `k`'s element type
// is therefore `DictionaryEntry<DictionaryEntry<int, int>, string>`.
constexpr const char* kEntryKeyedReceiver =
    "    var d := new Dictionary<int, int>(); d.Add(1, 2); "
    "    var k := new Dictionary<DictionaryEntry<int, int>, string>(); "
    "    for var e in d do k.Add(e, \"v\"); end for; ";

// ── THE ISSUE'S REPRO: `k.Contains(e2)` and `e2 in k` ───────────────────────
// stdlib §4.8: "`Contains(entry)` is `true` iff the key is present **and**
// the stored value equals `entry.Value`". `e2` is an entry OF `k`, so the key
// is present and the value is the stored one — the answer is `true`, and
// §17.5's `e2 in k` IS `k.Contains(e2)`, so it agrees.
//
// MEASURED on the base: the program was REFUSED by the front end with two
// §5.1 diagnostics, so this row is RED there.
std::string containsProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        + std::string(kEntryKeyedReceiver) +
        "    for var e2 in k do\n"
        "      Console.WriteLine($\"{k.Contains(e2)} {e2 in k}\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// ── THE `Remove` SPELLING ──────────────────────────────────────────────────
// stdlib §4.8: "`Remove(entry)` removes only when both match, else returns
// `false` with no change". `k2` holds the SAME key with the SAME value, so
// `k.Remove(e2)` matches on both halves and REMOVES the pair; afterwards the
// key is absent, so `k.Contains(e2)` is `false` and `k.Count` is 0.
//
// `k2` is a SECOND dictionary so that `k` is not mutated while it is being
// enumerated (the runtime rejects that with `InvalidOperationException`,
// which is a property of the ITERATION, not of this fix).
std::string removeProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        + std::string(kEntryKeyedReceiver) +
        "    var k2 := new Dictionary<DictionaryEntry<int, int>, string>();\n"
        "    for var e in d do k2.Add(e, \"v\"); end for;\n"
        "    for var e2 in k2 do\n"
        "      Console.WriteLine($\"{k.Contains(e2)}\");\n"
        "      Console.WriteLine($\"{k.Remove(e2)}\");\n"
        "      Console.WriteLine($\"{k.Contains(e2)}\");\n"
        "      Console.WriteLine($\"{k.Count}\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// ── THE LEAK ROW (200 iterations) ───────────────────────────────────────────
// 200 iterations of the probe over a table whose VALUE is a runtime-produced
// string: a per-probe leak (the entry's borrowed key or value retaining a
// reference the table never gives back) cannot hide under the sanitizer's
// noise at this count, and a double release is a use-after-free the crash
// oracle would see. 1 entry × 200 iterations × 2 spellings = 400 hits.
std::string loopTwoHundredProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d.Add(1, 2);\n"
        "    var k := new Dictionary<DictionaryEntry<int, int>, string>();\n"
        "    for var e in d do k.Add(e, $\"v{e.Key}\"); end for;\n"
        "    var hits := 0;\n"
        "    var j := 0;\n"
        "    while j < 200 do\n"
        "      for var e2 in k do\n"
        "        if k.Contains(e2) then hits := hits + 1; end if;\n"
        "        if e2 in k then hits := hits + 1; end if;\n"
        "      end for;\n"
        "      j := j + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(hits);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

}  // namespace

// ── THE REPRO: THE ENTRY FORMS ANSWER §4.8's RULE ──────────────────────────
// `k.Contains(e2)` and `e2 in k` both answer `true`, and they agree — §17.5
// makes the operator spelling the call.
BEZEL_TEST(codegen_dictionary_entry_keyed_by_entry_10196,
           the_entry_forms_answer_stdlib_4_8) {
    expectRunsCleanExact(containsProgram(), 0, "True True\n");
}

// ── THE `Remove` SPELLING REMOVES ONLY WHEN BOTH MATCH ─────────────────────
BEZEL_TEST(codegen_dictionary_entry_keyed_by_entry_10196,
           the_remove_entry_form_removes_the_pair_stdlib_4_8) {
    expectRunsCleanExact(removeProgram(), 0, "True\nTrue\nFalse\n0\n");
}

// ── THE LEAK ROW (200 iterations) ──────────────────────────────────────────
BEZEL_TEST(codegen_dictionary_entry_keyed_by_entry_10196,
           two_hundred_iterations_leak_nothing_spec_28_9) {
    expectRunsCleanExact(loopTwoHundredProgram(), 0, "400\n");
}
