// Spec-derived regression test for the fix-forward of #10045 — a
// `DictionaryEntry` operand that IS the receiver's own key type was refused by
// codegen as a "mismatched entry".
//
// THE SPEC.
//
// stdlib §4.20 (v0.361) declares
//
//   public class Counter<K>: IEnumerable<DictionaryEntry<K, int>> where K: hashable
//     method Increment(key: K, delta: int := 1);
//     method CountOf(key: K): int;
//     method Contains(key: K): bool;   // ... enables `key in tally`
//     method Remove(key: K): bool;
//
// and stdlib §4.8 declares `Dictionary<K, V>`'s own `Contains(key: K)` /
// `Remove(key: K)` beside the entry-shaped `ICollection<DictionaryEntry<K, V>>`
// forms. Spec §17.5: "`x in collection` evaluates to `true` if
// `collection.Contains(x)` is true". At `K = DictionaryEntry<string, int>` the
// keyed members take an entry EXACTLY (§5.1 identity), so `c.Contains(e)`,
// `c.Remove(e)` and `e in c` are the KEYED calls and must run.
//
// THE DEFECT (MEASURED on r30-c1 = 4bfebc142). #10045 (1da775a72) made
// codegen refuse any `DictionaryEntry` operand on a `Dictionary`-headed
// receiver whose type arguments differ from the receiver's K and V, and
// #10023's `in` arm already did the same. A `Counter<K>` is a
// `Dictionary`-headed `counterView`, and a `Dictionary<DictionaryEntry<…>, V>`
// has the entry as its K; in both the operand is the KEY, but the guard saw a
// "mismatched entry" and every such program failed to compile with
// "not yet implemented: codegen for this `Dictionary` call form" (or "… `in`
// expression form"). The first row is the rule-corpus case l4_20_9901
// verbatim.
//
// Cite: stdlib §4.20, stdlib §4.8, spec §17.5, §5.1, v0.361.

#include <string>

#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectRuns(const std::string& program, const std::string& expected) {
    JitResult r = runAot(program);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("not yet implemented") == std::string::npos);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

}  // namespace

// ── THE CORPUS ROW l4_20_9901, VERBATIM ─────────────────────────────────────
// stdlib §4.20: `Counter<K>.Contains(key: K)` / `CountOf(key: K)` at
// `K = DictionaryEntry<string, int>` take the entry exactly.
BEZEL_TEST(dictionary_entry_as_key_10045ff,
           counter_of_entries_contains_and_count_of_stdlib_4_20) {
    expectRuns(
        "module Conf;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int>(); d.Add(\"a\", 2);\n"
        "    var c := new Counter<DictionaryEntry<string, int>>();\n"
        "    for var e in d do c.Increment(e); Console.WriteLine($\"{c.Contains(e)} {c.CountOf(e)}\"); end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "True 1\n");
}

// ── THE COUNTER'S `Remove` AND `in` SPELLINGS ──────────────────────────────
// stdlib §4.20 `Remove(key: K)`, and spec §17.5's `e in c` IS `c.Contains(e)`.
BEZEL_TEST(dictionary_entry_as_key_10045ff,
           counter_of_entries_remove_and_in_stdlib_4_20_spec_17_5) {
    expectRuns(
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var c := new Counter<DictionaryEntry<int, int>>();\n"
        "    var d := new Dictionary<int, int>(); d.Add(1, 2); d.Add(3, 4);\n"
        "    for var e in d do c.Increment(e, 5); end for;\n"
        "    for var e in d do Console.WriteLine($\"{c.Contains(e)} {c.CountOf(e)} {e in c}\"); end for;\n"
        "    for var e in d do Console.WriteLine(c.Remove(e)); end for;\n"
        "    for var e in d do Console.WriteLine(e in c); end for;\n"
        "    Console.WriteLine(c.Count);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "True 5 True\nTrue 5 True\nTrue\nTrue\nFalse\nFalse\n0\n");
}

// ── A DICTIONARY KEYED BY ENTRIES ──────────────────────────────────────────
// stdlib §4.8's own `Contains(key: K)` / `Remove(key: K)` at
// `K = DictionaryEntry<int, int>`, and spec §17.5's `e in k`. (The key is
// an `int`/`int` entry on purpose: the `DictionaryEntry<string, …>` KEY
// shape is pinned by #10168's own row
// (tests/codegen/dictionary_entry_key_hash_10168_test.cpp) — before #10168
// the built-in entry's key compared by POINTER, so it answered `False` under
// ASan for ANY probe spelling, `ContainsKey` included. This row pins the
// codegen refusal, not that.)
BEZEL_TEST(dictionary_entry_as_key_10045ff,
           dictionary_keyed_by_entries_contains_remove_in_stdlib_4_8) {
    expectRuns(
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d.Add(1, 2); d.Add(3, 4);\n"
        "    var k := new Dictionary<DictionaryEntry<int, int>, string>();\n"
        "    for var e in d do k.Add(e, \"x\"); end for;\n"
        "    for var e in d do Console.WriteLine($\"{k.Contains(e)} {e in k}\"); end for;\n"
        "    for var e in d do Console.WriteLine(k.Remove(e)); end for;\n"
        "    for var e in d do Console.WriteLine($\"{k.Contains(e)} {e in k} {k.Count}\"); end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n",
        "True True\nTrue True\nTrue\nTrue\nFalse False 0\nFalse False 0\n");
}
