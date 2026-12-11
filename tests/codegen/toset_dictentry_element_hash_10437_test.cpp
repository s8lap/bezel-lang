// Spec-derived regression test for issue #10437 — `ToSet()` over an
// `Array<DictionaryEntry<string, V>>` emits MALFORMED IR, so the compiler
// aborts at IR verification instead of compiling the program.
//
// THE SPEC.
//
// stdlib §4.8 (v0.361) declares
//
//     public record DictionaryEntry<K, V>(Key: K, Value: V);
//
// — a POSITIONAL RECORD — and stdlib §4.8's `Dictionary<K, V>.ToArray()`
// materializes its entries as `Array<DictionaryEntry<K, V>>`. stdlib §5
// declares
//
//     public method ToSet(): owned Set<T> where T: hashable;
//
// and stdlib §4.10's `Set<T>` dedupes by the element's own hash/equality.
// spec §3.6's hashable row admits a positional record, and the entry is
// already the key type of the `Dictionary<DictionaryEntry<string, int>, V>`
// shape the rule corpus exercises (case `l4_20_9901`), so the element is
// hashable and the program is VALID.
//
// THE DEFECT (MEASURED on r30-c1 = 012af5805).
//
// The builtin `DictionaryEntry<K, V>` carries NO `TypeSymbol` (stdlib §4.8's
// declaration is a record, but neither spelling of the compiler-builtin
// TypeRef has a declaration), so `hashKeyRecordOfRef` — which asks for
// `rt->declaration` — declines it and the LINQ element-hash trampoline
// (`buildLinqHashTrampoline`) never recognised it as hashable. It fell
// through to the identity-hash fallback whose tail is
// `CreateZExtOrBitCast(v, i64())`, and `ZExt` accepts only integer and
// pointer operands — the entry's two-field struct `{ ptr, i32 }` reached it
// and tripped the verifier:
//
//     %1 = zext { ptr, i32 } %hash.v to i64
//     bezelc: codegen error: IR verification failed (malformed IR emitted;
//              see report above)
//
// So the program was rejected with an internal error instead of running.
//
// THE FIX.
//
// The entry is routed to the value-hash trampoline, whose `emitValueHashCode`
// folds the record's two components over their DECLARED types (the `Key` by
// §4.6's CONTENT when it is a `string`, the `Value` by its bits) — the same
// fold the dictionary-key path uses (fix #10168) and the same one the
// equality half uses (`emitValueEquality`'s entry arm), so spec §8.3's "if
// `a.Equals(b)` then `a.GetHashCode() = b.GetHashCode()`" holds.
//
// Cite: stdlib §4.8, §4.10, §5, spec §3.6, §8.3, §9.1, §4.6, v0.361.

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

// The 200 rounds the row loops, so the set's materialization (and the entry's
// co-owned Key string) is exercised hundreds of times under the sanitizer.
const int kRounds = 200;

}  // namespace

// ── THE ISSUE'S REPRO ───────────────────────────────────────────────────────
// stdlib §5's `ToSet(): owned Set<T> where T: hashable` over stdlib §4.8's
// `Dictionary<K, V>.ToArray()` materialization — the element type is the
// `DictionaryEntry<string, int>` entry, and the set holds it once (the
// dictionary has one entry).
BEZEL_TEST(DictionaryEntry_toset_element_hash_10437,
           toset_over_entry_array_compiles_and_counts_stdlib_5_spec_3_6) {
    std::string program =
        "module M;\n"
        "public class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int>(); d.Add(\"a\", 2);\n"
        "    for var round in 0..<200 do\n"
        "      var arr := d.ToArray();\n"
        "      var s := arr.ToSet();\n"
        "      Console.WriteLine($\"{s.Count}\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
    std::string expected;
    for (int i = 0; i < kRounds; ++i) expected += "1\n";
    expectRuns(program, expected);
}
