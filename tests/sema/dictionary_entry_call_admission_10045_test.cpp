// Spec-derived regression test for issue #10045 — `d.Contains(e)` was
// ADMITTED when `e` is a `DictionaryEntry<K', V'>` whose type arguments do NOT
// match the receiver's `Dictionary<K, V>`, and codegen then hashed the ENTRY
// STRUCT's bytes as if they were the key.
//
// THE SPEC.
//
// Spec §17.5 (v0.361, verbatim):
//
//   "`x in collection` evaluates to `true` if `collection.Contains(x)` is
//    true. … **A nullable left operand.** `in` states no nullability rule of
//    its own: `x in c` *is* the call `c.Contains(x)`, so the left operand is
//    admitted exactly when it is admissible as that call's argument under the
//    ordinary conversion rules (§5.1)."
//
// and stdlib §4.8 (v0.361, verbatim):
//
//   "The entry-shaped `ICollection<DictionaryEntry<K, V>>` forms (reachable
//    per §1's elision rule) behave as follows: `Add(entry)` is
//    `Add(entry.Key, entry.Value)` — `ArgumentException` on a present key;
//    `Contains(entry)` is `true` iff the key is present **and** the stored
//    value equals `entry.Value` under the type's standard equality;
//    `Remove(entry)` removes only when both match, else returns `false` with
//    no change."
//
// `Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>` (stdlib §4.8), so the
// entry-shaped members' parameter is `DictionaryEntry<K, V>` — THE RECEIVER'S
// OWN element type — while the class's own member beside it is
// `Contains(key: K)`. §5.1's implicit-conversion table is CLOSED: it lists
// no record→primitive row (so a `DictionaryEntry<K', V'>` is not the KEYED
// form's argument) and no record→other-record row (so a `DictionaryEntry<K',
// V'>` whose type arguments differ from the receiver's is not the ENTRY form's
// argument either). ⇒ a mismatched entry is admissible at NEITHER overload,
// and the call is a COMPILE ERROR.
//
// THE DEFECT (issue #10045, MEASURED on the base `r30-c1` = 3d2544395).
// The CALL path's sema arm `entryShapedPos`
// (src/sema/ExprTypecheck_Calls.cpp) keyed on the argument's HEAD NAME only
// (`argTy->headName() == "DictionaryEntry"`), with no test of the entry's type
// arguments against the receiver's. So the mismatched entry was ADMITTED, and
// the CODEGEN's `dictEntryForm` (src/codegen/LlvmBackend_Calls.cpp) — which
// DOES require the identity — fell through to the KEYED arm, which spills the
// whole `{K, V}` entry struct into the key slot and lets the runtime hash the
// slot's first `key_size` bytes (the entry's own `Key` field):
//
//   var d := new Dictionary<int, int>(); d[1] := 10;
//   var other := new Dictionary<int, string>(); other[1] := "x";
//   for var e in other do Console.WriteLine(d.Contains(e)); end for;
//
// compiled with NO diagnostic and printed `True` — the KEY comparison, not
// §4.8's rule ("the key is present AND the stored value equals
// `entry.Value`"): the entry's value is `"x"` and the stored value is `10`,
// so even the entry form would answer `false`, and the entry form is not this
// overload at all.
//
// This is the CALL-path twin of #10023 (`e in d`), whose sema arm
// (`inEntrySource`, src/sema/ExprTypecheck_Exprs.cpp) ALREADY requires the
// identity — so the two spellings of ONE question disagreed.
//
// ORACLE. `runAot` fills `diagnostics` only on a REJECT, so the reject rows
// assert the PRESENCE of the §5.1 diagnostic (and that the program did not
// run) — the pre-fix behaviour was a program that COMPILED and answered
// `True`, so every row below is RED there and GREEN here. The single boundary
// control row runs 200 iterations of the ADMITTED (matching-entry) shape under
// `runAotChecked` (the strict LSan oracle) and asserts the exact stdout, the
// exit code and a clean sanitizer leg.
//
// ⚠ THE DIAGNOSTIC NAMES THE RECEIVER'S FAMILY, NOT THE ENTRY. The refusal
// reuses the ordinary §5.1 wording the receiver's own KEYED operand already
// gets ("the argument to `Dictionary<T>.Contains`" / "the argument to
// `Dictionary<T>.Remove`"), so no diagnostic TEXT changed.
//
// Cite: spec §17.5, §5.1, stdlib §4.8, stdlib §4.1, stdlib §1, v0.361.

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

// §5.1's own wording for a record source at a primitive target.
const char kNotConvertible[] =
    "has a type that is not implicitly convertible to the target type (§5.1)";
// §5.1's own wording for the record that IS the source.
const char kRecordSource[] =
    "the source is the record `DictionaryEntry<K, V>` (stdlib §4.8)";

// The program is REFUSED with §5.1's ordinary record-to-`K` diagnostic, and
// with nothing else: exactly ONE error diagnostic, carrying `needle`.
//
// The COUNT matters as much as the needle: the pre-fix program COMPILED, so
// on the base there is no diagnostic at all, and a row that only checked
// "some error was reported" could pass on a program refused for an unrelated
// reason.
void expectRefusedByS51(const std::string& program, const char* needle) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    std::string text = diagnosticText(r);
    std::size_t errors = 0;
    bool sawNeedle = false;
    bool sawRecord = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        ++errors;
        if (d.message.find(needle) != std::string::npos) sawNeedle = true;
        if (d.message.find(kRecordSource) != std::string::npos)
            sawRecord = true;
    }
    BEZEL_EXPECT_EQ(errors, std::size_t(1));
    BEZEL_EXPECT_TRUE(sawNeedle);
    BEZEL_EXPECT_TRUE(sawRecord);
    BEZEL_EXPECT_TRUE(text.find(kNotConvertible) != std::string::npos);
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

// ── THE ISSUE'S REPRO (verbatim, issue #10045's "Repro" block) ─────────────
// The receiver is `Dictionary<int, int>`; the operand is a
// `DictionaryEntry<int, string>` — the VALUE mismatches.
std::string issueReproProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d[1] := 10;\n"
        "    var other := new Dictionary<int, string>(); other[1] := \"x\";\n"
        "    for var e in other do\n"
        "      Console.WriteLine(d.Contains(e));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The KEY mismatches: the receiver is `Dictionary<int, int>` and the operand
// is a `DictionaryEntry<string, int>`.
std::string keyMismatchProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d[1] := 10;\n"
        "    var other := new Dictionary<string, int>(); other[\"a\"] := 1;\n"
        "    for var e in other do\n"
        "      Console.WriteLine(d.Contains(e));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// BOTH type arguments mismatch: the receiver is `Dictionary<int, int>` and
// the operand is a `DictionaryEntry<string, string>`.
std::string bothMismatchProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d[1] := 10;\n"
        "    var other := new Dictionary<string, string>(); other[\"a\"] := \"x\";\n"
        "    for var e in other do\n"
        "      Console.WriteLine(d.Contains(e));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The `Remove` spelling of the issue's repro: stdlib §4.8's
// "`Remove(entry)` removes only when both match, else returns `false` with
// no change" — the entry form's parameter is `DictionaryEntry<K, V>` at the
// receiver's OWN K and V, so a mismatched entry is not that overload.
std::string removeReproProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d[1] := 10;\n"
        "    var other := new Dictionary<int, string>(); other[1] := \"x\";\n"
        "    for var e in other do\n"
        "      Console.WriteLine(d.Remove(e));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The `Remove` spelling with the KEY mismatching.
std::string removeKeyMismatchProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d[1] := 10;\n"
        "    var other := new Dictionary<string, int>(); other[\"a\"] := 1;\n"
        "    for var e in other do\n"
        "      Console.WriteLine(d.Remove(e));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The `Remove` spelling with BOTH type arguments mismatching.
std::string removeBothMismatchProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>(); d[1] := 10;\n"
        "    var other := new Dictionary<string, string>(); other[\"a\"] := \"x\";\n"
        "    for var e in other do\n"
        "      Console.WriteLine(d.Remove(e));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// CONTROL (boundary): stdlib §4.8's entry-shaped `Contains(entry)` over a
// `Dictionary<K, V>` is UNCHANGED — the entry's type arguments MATCH the
// receiver's, so the entry form is admitted and answers §4.8's rule ("the key
// is present AND the stored value equals `entry.Value`"): every one of the 20
// entries is found, 20 × 200 = 4000.
//
// 200 iterations over RUNTIME-PRODUCED string keys and values (an
// interpolated string is a fresh allocation; a literal is an immortal
// sentinel, so a literal could not tell a balanced reference count from an
// unbalanced one).
//
// RED under the plausible wrong fix that drops the entry exemption EVERYWHERE
// (the one that would refuse `d.Contains(entry)` along with the mismatched
// entries).
std::string matchingEntryLoopProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, string>();\n"
        "    var i := 0;\n"
        "    while i < 20 do\n"
        "      d[$\"k{i}\"] := $\"v{i}\";\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    var hits := 0;\n"
        "    var j := 0;\n"
        "    while j < 200 do\n"
        "      for var e in d do\n"
        "        if d.Contains(e) then hits := hits + 1; end if;\n"
        "      end for;\n"
        "      j := j + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(hits);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

}  // namespace

// ── THE REPRO: THE CALL SPELLING IS REFUSED ─────────────────────────────────
// stdlib §4.8's entry form's parameter is `DictionaryEntry<K, V>` at the
// receiver's OWN K and V; the VALUE here mismatches, so the operand is
// checked as a KEY and §5.1 refuses it. MEASURED on the base: the program
// compiled and printed `True`.
BEZEL_TEST(dictionary_entry_call_admission_10045,
           the_call_spelling_is_refused_spec_17_5) {
    expectRefusedByS51(issueReproProgram(),
                       "the argument to `Dictionary<T>.Contains`");
}

// ── THE KEY MISMATCHES TOO ──────────────────────────────────────────────────
// `Dictionary<int, int>` and `DictionaryEntry<string, int>`: §5.1's closed
// table has no record→primitive row (so not the KEYED form) and no
// record→other-record row (so not the ENTRY form either).
BEZEL_TEST(dictionary_entry_call_admission_10045,
           the_key_mismatch_is_refused_spec_17_5) {
    expectRefusedByS51(keyMismatchProgram(),
                       "the argument to `Dictionary<T>.Contains`");
}

// ── BOTH TYPE ARGUMENTS MISMATCH ───────────────────────────────────────────
BEZEL_TEST(dictionary_entry_call_admission_10045,
           the_entry_mismatch_is_refused_spec_17_5) {
    expectRefusedByS51(bothMismatchProgram(),
                       "the argument to `Dictionary<T>.Contains`");
}

// ── THE `Remove` SPELLING IS REFUSED TOO ────────────────────────────────────
// stdlib §4.8 declares `Remove(entry)` beside the class's own
// `Remove(key: K)`, and its parameter is the receiver's OWN element type —
// so a mismatched entry is admissible at NEITHER, exactly as for
// `Contains(entry)`.
BEZEL_TEST(dictionary_entry_call_admission_10045,
           the_remove_spelling_is_refused_spec_17_5) {
    expectRefusedByS51(removeReproProgram(),
                       "the argument to `Dictionary<T>.Remove`");
}

// ── THE `Remove` SPELLING WITH THE KEY MISMATCHING ─────────────────────────
BEZEL_TEST(dictionary_entry_call_admission_10045,
           the_remove_key_mismatch_is_refused_spec_17_5) {
    expectRefusedByS51(removeKeyMismatchProgram(),
                       "the argument to `Dictionary<T>.Remove`");
}

// ── THE `Remove` SPELLING WITH BOTH MISMATCHING ────────────────────────────
BEZEL_TEST(dictionary_entry_call_admission_10045,
           the_remove_entry_mismatch_is_refused_spec_17_5) {
    expectRefusedByS51(removeBothMismatchProgram(),
                       "the argument to `Dictionary<T>.Remove`");
}

// ── CONTROL: THE MATCHING ENTRY FORM IS UNCHANGED ──────────────────────────
// CONTROL (boundary): stdlib §4.8's entry-shaped `Contains(entry)` over a
// `Dictionary<K, V>` is untouched by this fix: the entry's type arguments
// match the receiver's, so the entry form is admitted and still answers §4.8's
// rule ("the key is present AND the stored value equals `entry.Value`"). 200
// iterations over runtime-produced keys and values, under the strict LSan
// oracle.
BEZEL_TEST(dictionary_entry_call_admission_10045,
           the_matching_entry_form_still_answers_stdlib_4_8) {
    expectRunsCleanExact(matchingEntryLoopProgram(), 0, "4000\n");
}
