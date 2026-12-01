// Spec-derived regression test for issue #10083 — `Counter<K>` admitted the
// ENTRY form `c.Contains(e)` (and, since #10023, `e in c`) for a
// `DictionaryEntry<K, int>` operand.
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
// and stdlib §4.20 (v0.361, verbatim):
//
//   "public class Counter<K>: IEnumerable<DictionaryEntry<K, int>> where K:
//    hashable
//      public constructor();
//      public method Increment(key: K, delta: int := 1);
//      public method CountOf(key: K): int;
//      public method Contains(key: K): bool;   // distinguishes present-at-zero
//                                               // from absent; enables `key in
//                                               // tally` (spec §17.5)
//      public method Remove(key: K): bool;
//      public method Clear();
//      public pure readonly property Count: int;
//      public pure readonly property Total: int;
//    end Counter;"
//
// `Counter<K>` declares `Contains(key: K)` and NOTHING else that takes an
// argument — NO entry form. Its `IEnumerable<DictionaryEntry<K, int>>`
// conformance (stdlib §4.1) declares no `Contains` at all, so the §5 LINQ
// `Contains(value: T)` is unreachable at a `Counter` receiver BY NAME (stdlib
// §1's block-by-name rule: "an instance member blocks a same-named
// extension"). §17.5's structural lookup therefore selects
// `Counter<K>.Contains(key: K)`, whose parameter is the KEY — so the ENTRY
// operand is NOT admissible, and §5.1's closed conversion table refuses it
// ("the source is the record `DictionaryEntry<K, V>` … and §5.1's
// implicit-conversion table is closed and lists no conversion from a record to
// a primitive type").
//
// THE DEFECT (issue #10083, measured on the base `r30-c1` = a3503cafa).
// `Counter<K>` is resolved onto the `Dictionary<K, int>` it is lowered onto
// (`TypeRef::counterView`, src/sema/TypeResolution_Names.cpp), so BOTH sema
// entry arms — the CALL path's `entryShapedPos` and the `in` path's
// `inEntrySource` — read the receiver's head name, which is `Dictionary`, and
// fired:
//
//   * `c.Contains(e)` compiled and printed `True` — the §4.8 ENTRY form's
//     probe ("present AND the stored value matches"), read over the Counter's
//     counts;
//   * `e in c` compiled and printed `True` — the same over-admission, at the
//     OPERATOR spelling #10023 opened;
//   * `c.Remove(e)` compiled and then threw `InvalidOperationException` at
//     run time (exit 70).
//
// THE FIX (two arms, one rule): the entry exemption fires only for a receiver
// that really declares the entry `Contains`/`Remove` — stdlib §4.8's
// `Dictionary<K, V>`, whose `ICollection<DictionaryEntry<K, V>>` conformance
// (§4.1) makes `Add(entry)` / `Contains(entry)` / `Remove(entry)` public
// members of the class beside its own keyed forms (stdlib §1's elision
// rule). The `Counter<K>` VIEW is excluded: stdlib §4.20 declares no entry
// form. §4.9's `OwningDictionary<K, V>` (IDisposable only) and §4.17's
// `SortedDictionary<K, V>` (read-only `IReadOnlyCollection<T>`, which
// declares no `Contains`) declare no entry form either and keep refusing the
// entry, as they must.
//
// ORACLE. `runAot` fills `diagnostics` only on a REJECT, so the reject rows
// assert the PRESENCE of the §5.1 diagnostic (and that the program did not
// run) — the pre-fix behaviour was a program that COMPILED and answered
// `True`, so the row is RED there and GREEN here. The two boundary control
// rows run 200 iterations of the admitted shapes under `runAotChecked` (the
// strict LSan oracle) and assert the exact stdout, the exit code and a clean
// sanitizer leg.
//
// ⚠ THE DIAGNOSTIC NAMES THE VIEW'S HEAD. `Counter<K>` is the `Dictionary<K,
// int>` it is lowered onto, so its diagnostics already say
// "the argument to `Dictionary<T>.Contains`" / "the left operand of `in` over
// `Dictionary`" — the wording the Counter's own KEYED operand already gets
// (MEASURED on the base: `c.Contains(1.5)` and `1.5 in c` produce exactly
// those two sentences). Those sentences are pinned below, so this test also
// pins that the refusal does not CHANGE them.
//
// Cite: spec §17.5, §5.1, stdlib §4.20, stdlib §4.8, stdlib §4.1, stdlib §1,
// v0.361.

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

// ── THE ISSUE'S REPRO (verbatim, issue #10083's "Repro" block) ─────────────
// The CALL spelling: `c.Contains(e)` over a `DictionaryEntry<string, int>`.
std::string reproProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var c := new Counter<string>(); c.Increment(\"a\", 1);\n"
        "    for var e in c do Console.WriteLine($\"{c.Contains(e)}\"); end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The OPERATOR spelling: `e in c` — §17.5's "the left operand is admitted
// exactly when it is admissible as that call's argument", so the two
// spellings must answer the SAME question (and #10023 made the operator
// spelling ADMIT the entry, which is the over-admission this issue fixes).
std::string operatorProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var c := new Counter<string>(); c.Increment(\"a\", 1);\n"
        "    for var e in c do Console.WriteLine($\"{e in c}\"); end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The THIRD spelling the entry arm opened: stdlib §4.20 declares
// `Remove(key: K)` and no entry form, so `c.Remove(e)` is refused too. On
// the base it COMPILED and threw `InvalidOperationException` at run time
// (exit 70).
std::string removeProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var c := new Counter<string>(); c.Increment(\"a\", 1);\n"
        "    for var e in c do Console.WriteLine($\"{c.Remove(e)}\"); end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// CONTROL (boundary 1): stdlib §4.20's KEYED forms keep their meaning —
// `c.Contains(key)` is `Counter<K>.Contains(key: K)` and `key in c` IS that
// call (§17.5). 200 iterations over 20 RUNTIME-PRODUCED keys (a literal key
// is an immortal sentinel and could not tell a balanced reference count from
// an unbalanced one): 20 keys × 200 iterations × 2 spellings = 8000 hits.
//
// RED under the plausible wrong fix that refuses the keyed form too — i.e.
// one that keys the refusal on the receiver's HEAD NAME ("Dictionary") rather
// than on the operand's type.
std::string counterKeyedLoopProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var c := new Counter<string>();\n"
        "    var i := 0;\n"
        "    while i < 20 do\n"
        "      c.Increment($\"k{i}\");\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    var hits := 0;\n"
        "    var j := 0;\n"
        "    while j < 200 do\n"
        "      var k := 0;\n"
        "      while k < 20 do\n"
        "        var key := $\"k{k}\";\n"
        "        if c.Contains(key) then hits := hits + 1; end if;\n"
        "        if key in c then hits := hits + 1; end if;\n"
        "        k := k + 1;\n"
        "      end while;\n"
        "      j := j + 1;\n"
        "    end while;\n"
        "    Console.WriteLine(hits);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// CONTROL (boundary 2): stdlib §4.8's entry-shaped `Contains(entry)` over a
// `Dictionary<K, V>` is UNCHANGED — `e in d` IS `d.Contains(e)` (§17.5), and
// the entry form's probe is "the key is present AND the stored value equals
// `entry.Value`", so every one of the 20 entries is found: 20 × 200 = 4000.
//
// RED under the plausible wrong fix that drops the entry exemption
// EVERYWHERE (the one that would refuse `e in d` along with `e in c`).
std::string dictionaryEntryLoopProgram() {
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
        "        if e in d then hits := hits + 1; end if;\n"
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
// stdlib §4.20 declares `Contains(key: K): bool` and no entry form, so
// `c.Contains(e)` is not §17.5's admitted call and §5.1 refuses the entry.
// MEASURED on the base: it compiled and printed `True`.
BEZEL_TEST(counter_entry_contains_admission_10083,
           the_call_spelling_is_refused_spec_17_5) {
    expectRefusedByS51(reproProgram(),
                       "the argument to `Dictionary<T>.Contains`");
}

// ── THE OPERATOR SPELLING ANSWERS THE SAME QUESTION ────────────────────────
// §17.5: "`x in collection` evaluates to `true` if `collection.Contains(x)`
// is true" and "the left operand is admitted exactly when it is admissible as
// that call's argument". The call is refused, so the operator is refused.
// MEASURED on the base: it compiled and printed `True` (#10023 opened it).
BEZEL_TEST(counter_entry_contains_admission_10083,
           the_operator_spelling_is_refused_spec_17_5) {
    expectRefusedByS51(operatorProgram(),
                       "the left operand of `in` over `Dictionary`");
}

// ── THE `Remove` SPELLING IS REFUSED TOO ────────────────────────────────────
// stdlib §4.20 declares `Remove(key: K): bool`; the entry arm covered
// `Remove(entry)` as well, so `c.Remove(e)` was admitted too — and threw
// `InvalidOperationException` at run time (MEASURED on the base, exit 70).
BEZEL_TEST(counter_entry_contains_admission_10083,
           the_remove_spelling_is_refused_stdlib_4_20) {
    expectRefusedByS51(removeProgram(),
                       "the argument to `Dictionary<T>.Remove`");
}

// ── CONTROL: THE KEYED FORMS KEEP THEIR MEANING ────────────────────────────
// CONTROL (boundary 1): `c.Contains(key)` and `key in c` are §4.20's KEYED
// forms and must keep compiling, running and answering "is this key
// present?". 200 iterations over runtime-produced keys, under the strict
// LSan oracle.
BEZEL_TEST(counter_entry_contains_admission_10083,
           the_keyed_forms_still_answer_stdlib_4_20) {
    expectRunsCleanExact(counterKeyedLoopProgram(), 0, "8000\n");
}

// ── CONTROL: THE DICTIONARY ENTRY FORM IS UNCHANGED ────────────────────────
// CONTROL (boundary 2): stdlib §4.8's entry-shaped `Contains(entry)` over a
// `Dictionary<K, V>` is untouched by this fix: `e in d` is still admitted and
// still answers §4.8's rule ("the key is present AND the stored value equals
// `entry.Value`"). 200 iterations, under the strict LSan oracle.
BEZEL_TEST(counter_entry_contains_admission_10083,
           the_dictionary_entry_form_still_answers_stdlib_4_8) {
    expectRunsCleanExact(dictionaryEntryLoopProgram(), 0, "4000\n");
}
