// Spec-derived regression test for issue #10168 — a `DictionaryEntry<string, …>`
// used as a HASH KEY is matched by raw bytes, so a probe that carries an
// equal-content string OBJECT (not the same object) is not found.
//
// THE SPEC.
//
// stdlib §4.8 (v0.361) declares
//
//     public record DictionaryEntry<K, V>(Key: K, Value: V);
//
// — a POSITIONAL RECORD — beside `Dictionary<K, V>`'s own
// `ContainsKey(key: K)` / `Contains(key: K)`; stdlib §4.20 declares
// `Counter<K>`'s `Contains(key: K)` / `CountOf(key: K)`; spec §17.5 makes
// `x in collection` the call `collection.Contains(x)`.
//
// So the key's identity is the entry's RECORD equality: spec §9.1 gives a
// positional record "value equality (`=`, `<>`) based on all positional
// fields", spec §8.3's positional-record row gives it "field-by-field value
// equality" and a hash "of all positional fields", and §9.3's admissible-
// component list admits a `string` component — whose equality is §4.6's
// CONTENT equality, not pointer identity. spec §8.3 also states the invariant
// a hash container depends on: "if `a.Equals(b)` then `a.GetHashCode() =
// b.GetHashCode()`".
//
// THE DEFECT (MEASURED on r30-c1 = fed208fe3).
//
// The builtin `DictionaryEntry<K, V>` carries NO `TypeSymbol` (stdlib §4.8's
// declaration is a record, but neither spelling of the compiler-builtin
// TypeRef has a declaration — the synthetic one only an `importedName`, the
// WRITTEN one none at all), so `recordTypeOfRef` / `hashKeyRecordOfRef` — which
// ask for `rt->declaration` — decline it and the codegen's record machinery
// never sees it. The entry's two components therefore fell to the SHAPE-driven
// fallback: `emitValueEquality` compared the `Key` (a `string`) by POINTER
// while `emitValueHashCode` folded the same component by CONTENT — a
// hash/equality disagreement.
//
// The emitted code (MEASURED with `llvm-objdump` on `bezelc -c`):
//
//     <bz$valkey$eq>:    movq (%rdi), %rax ; cmpq (%rsi), %rax   ← POINTER
//     <bz$valkey$hash>:  … folds the string's CODE POINTS …        ← CONTENT
//
// The entry was found only when the probe carried the very same string
// OBJECT. A probe built from a DIFFERENT string object with equal content
// missed in the PLAIN build too (`False False False`), and the issue's own
// repro — whose probe is the for-in entry, a string object the allocator may
// or may not hand back — missed under ASan, where the allocator does not
// recycle the freed address.
//
// Cite: stdlib §4.8, §4.20, spec §17.5, §9.1, §8.3, §9.3, §4.6, v0.361.

#include <string>

#include "support/aot_support.hpp"  // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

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
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                    leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the exact expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void expectRuns(const std::string& program, const std::string& expected) {
    const JitResult r = runAot(program);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("not yet implemented") == std::string::npos);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// The 200 rounds the row loops, so the key slot's copy of the entry's Key
// string is exercised hundreds of times under the sanitizer.
const int kRounds = 200;

// The issue's own setup: a `Dictionary<string, int>` with one entry, and a
// PROBE built from a DIFFERENT string object with the SAME content — the
// issue's own prediction ("A probe built from a different string object with
// equal content should also miss in the plain build"). The literal "a" is the
// probe's Key; the for-in entry's Key is the dictionary's own rebuilt copy of
// it, so the two are equal by §4.6 and distinct by identity.
//
// The probe is used INSIDE the inserting loop, where the entry the table
// copied is still alive — the table's key slot holds a BORROW of that string
// (§28.11's copy row), so a probe issued after the loop would read a
// released string; that lifetime defect is a separate, filed issue and is
// NOT what this row pins.
const char* kSetup =
    "    var d := new Dictionary<string, int>(); d.Add(\"a\", 2);\n"
    "    var probe := new DictionaryEntry<string, int>(\"a\", 2);\n";

}  // namespace

// ── THE DICTIONARY KEY ───────────────────────────────────────────────────────
// stdlib §4.8: `Dictionary<K, V>`'s `ContainsKey(key: K)` / `Contains(key: K)`
// at `K = DictionaryEntry<string, int>`, and spec §17.5's `probe in k` — the
// same question (§17.5: "`x in collection` evaluates to `true` if
// `collection.Contains(x)` is true").
BEZEL_TEST(DictionaryEntry_hash_key_10168,
           dictionary_keyed_by_entry_probe_is_found_stdlib_4_8_spec_17_5) {
    std::string program =
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n" +
        std::string(kSetup) +
        "    for var round in 0..<200 do\n"
        "      var k := new Dictionary<DictionaryEntry<string, int>, string>();\n"
        "      for var e in d do\n"
        "        k.Add(e, \"x\");\n"
        "        Console.WriteLine($\"{k.ContainsKey(probe)} {k.Contains(probe)} {probe in k}\");\n"
        "      end for;\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    std::string expected;
    for (int i = 0; i < kRounds; ++i) expected += "True True True\n";
    expectRuns(program, expected);
}

// ── THE COUNTER KEY ─────────────────────────────────────────────────────────
// stdlib §4.20: `Counter<K>`'s `Contains(key: K)` / `CountOf(key: K)` at
// `K = DictionaryEntry<string, int>` (the Counter view is typed as a
// `Dictionary<K, int>`), and spec §17.5's `probe in c`.
BEZEL_TEST(DictionaryEntry_hash_key_10168,
           counter_keyed_by_entry_probe_is_found_stdlib_4_20_spec_17_5) {
    std::string program =
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n" +
        std::string(kSetup) +
        "    for var round in 0..<200 do\n"
        "      var c := new Counter<DictionaryEntry<string, int>>();\n"
        "      for var e in d do\n"
        "        c.Increment(e);\n"
        "        Console.WriteLine($\"{c.Contains(probe)} {c.CountOf(probe)} {probe in c}\");\n"
        "      end for;\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    std::string expected;
    for (int i = 0; i < kRounds; ++i) expected += "True 1 True\n";
    expectRuns(program, expected);
}
