// Spec-derived regression test for issue #10023 — `e in d` over a Dictionary
// with a `DictionaryEntry` operand is refused as a §5.1 record-to-primitive
// conversion, but §17.5 makes it the admitted call `d.Contains(e)`.
//
// THE SPEC. Spec §17.5 (v0.361, verbatim):
//
//   "`x in collection` evaluates to `true` if `collection.Contains(x)` is
//    true. … **A nullable left operand.** `in` states no nullability rule of
//    its own: `x in c` *is* the call `c.Contains(x)`, so the left operand is
//    admitted exactly when it is admissible as that call's argument under the
//    ordinary conversion rules (§5.1)."
//
// and stdlib §4.8 (v0.355, verbatim):
//
//   "The entry-shaped `ICollection<DictionaryEntry<K, V>>` forms (reachable
//    per §1's elision rule) behave as follows: `Add(entry)` is
//    `Add(entry.Key, entry.Value)` — `ArgumentException` on a present key;
//    `Contains(entry)` is `true` iff the key is present **and** the stored
//    value equals `entry.Value` under the type's standard equality;
//    `Remove(entry)` removes only when both match, else returns `false` with
//    no change."
//
// `Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>` (stdlib §4.8, and
// docs/Bezel_For_Code_Generation.md §5), so `Contains(entry)` is a public
// member of the concrete class BESIDE its own keyed `Contains(key: K)`
// (stdlib §1's elision rule). ⇒ `e in d` IS `d.Contains(e)` (stdlib §4.8), and the two
// spellings must answer the same question.
//
// THE DEFECT (issue #10023, measured on r30-c1):
//
//     var d := new Dictionary<string, int>(); d["a"] := 1;
//     for var e in d do
//       if e in d then Console.WriteLine("x"); end if;
//     end for;
//
// was REJECTED with
//
//     the left operand of `in` over `Dictionary` has a type that is not
//     implicitly convertible to the target type (§5.1): the source is the
//     record `DictionaryEntry<K, V>` (stdlib §4.8), and §5.1's
//     implicit-conversion table is closed and lists no conversion from a
//     record to a primitive type — read the entry's `.Key` or `.Value`
//     instead
//
// — a rationale that does not apply to a `Contains(item: DictionaryEntry<K,
// V>)` argument, which stdlib §4.8 declares. The `in` path's sema gate types
// the left operand against the KEY type, so the entry arrives with a
// PRIMITIVE target and §5.1's closed table refuses it; the CALL path
// (`d.Contains(e)`) already admitted the same entry (fix #9975's
// `allowDictionaryEntrySource`) and already had a codegen entry arm (fix
// #8169). Only the `in` spelling was missing.
//
// THE FIX. Two halves, in that order:
//
//   1. CODEGEN — `src/codegen/LlvmBackend_Exprs.cpp`'s `in` lowering grows
//      the ENTRY arm: `e in d` lowers through the SAME §4.8 probe the CALL
//      path's `d.Contains(e)` uses (one `bz_dict_try_get_*` — "present" AND
//      the stored value — followed by the type's standard equality). The
//      probe lives in `src/codegen/LlvmBackend_DictEntry.hpp`, the ONE place
//      both paths read, so the two spellings cannot drift.
//
//   2. SEMA — `src/sema/ExprTypecheck_Exprs.cpp`'s `in` site passes
//      `allowDictionaryEntrySource` at the entry-shaped position, the same
//      exemption `checkBuiltinCollectionCallArgs` passes at the CALL
//      position.
//
// The order matters: with the sema admission alone the `in` path had no
// entry arm and the entry struct reached the KEY encoder, which emitted
// MALFORMED IR ("Invalid operand types for ICmp instruction" — `icmp eq
// { ptr, i32 } %52, zeroinitializer`).
//
// SCOPE. Only `Dictionary<K, V>` (stdlib §4.8) carries the entry forms: stdlib §4.9's
// `OwningDictionary<K, V>` conforms to `IDisposable` ONLY, and stdlib §4.17's
// `SortedDictionary<K, V>` conforms to the read-only
// `IReadOnlyCollection<DictionaryEntry<K, V>>` — and `IReadOnlyCollection<T>`
// declares NO `Contains` (stdlib §4.1), so `SortedDictionary`'s
// `Contains(key: K)` is the KEYED alias and there is no entry form there.
//
// ⚠ THE ORACLE TRAP. `runAot` fills `diagnostics` only on a REJECT, so
// "this program draws no diagnostic X" is VACUOUS on a program that compiles
// (scripts/check_vacuous_tests.py). Every row below asserts on the program's
// OBSERVED OUTPUT (stdout / exit code), and every leak row goes through
// `runAotChecked` (which hardcodes `detect_leaks = true`).

#include <initializer_list>
#include <string>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// The issue's repro, VERBATIM (issue #10023's "Repro" block).
std::string reproProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int>(); d[\"a\"] := 1;\n"
        "    for var e in d do\n"
        "      if e in d then Console.WriteLine(\"x\"); end if;\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The same repro, but printing the ANSWER rather than a marker — the row
// that reads the data the fix handles (a row whose body is a constant cannot
// see a fix that misreads its arguments).
std::string intIntProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    d[2] := 20;\n"
        "    var hits := 0;\n"
        "    for var e in d do\n"
        "      if e in d then hits := hits + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(hits);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// RUNTIME-PRODUCED string keys and values (an interpolated string is a fresh
// allocation; a literal is an immortal sentinel, so a literal could not tell
// a balanced reference count from an unbalanced one).
std::string stringStringProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, string>();\n"
        "    var i := 0;\n"
        "    while i < 100 do\n"
        "      d[$\"k{i}\"] := $\"v{i}\";\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    var hits := 0;\n"
        "    for var e in d do\n"
        "      if e in d then hits := hits + 1; end if;\n"
        "    end for;\n"
        "    Console.WriteLine(hits);\n"
        "    Console.WriteLine(d[\"k42\"]);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// §4.8: "`Contains(entry)` is `true` iff the key is present **and** the
// stored value equals `entry.Value`" — the key is ABSENT here, so the answer
// is `false` however the value compares.
std::string missingEntryProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    var other := new Dictionary<int, int>();\n"
        "    other[2] := 20;\n"
        "    for var e in other do\n"
        "      Console.WriteLine(e in d);\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// The OTHER half of §4.8's rule: the key IS present but the stored value
// DIFFERS from the entry's own Value, so the answer is `false` — the row
// that separates "the key is there" from "the key AND the value are there".
std::string valueMismatchProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<int, int>();\n"
        "    d[1] := 10;\n"
        "    var other := new Dictionary<int, int>();\n"
        "    other[1] := 99;\n"
        "    for var e in other do\n"
        "      Console.WriteLine(e in d);\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// §17.5: "Negated membership is written `not (x in c)` — the parentheses are
// required because unary `not` binds tighter than the relational `in`". The
// entry IS in the dictionary, so the negation is `false`.
std::string negatedProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int>(); d[\"a\"] := 1;\n"
        "    for var e in d do\n"
        "      Console.WriteLine(not (e in d));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// 200 iterations of the probe over a table of RUNTIME-PRODUCED string keys
// and values: the reference counts have to balance exactly (the table's own
// +1 per stored value, the entry's own reference, and the table's scope-end
// release), or this leaks. 200 × 20 probes, so a per-probe leak cannot hide
// under the sanitizer's noise.
std::string loopTwoHundredProgram() {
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

// CONTROL (boundary): the KEYED operand keeps its current meaning. `k in d`
// is `d.Contains(k)` — the KEYED form, which is a different overload from the
// entry form, and it must keep answering "is this key present?".
std::string keyedProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var d := new Dictionary<string, int>(); d[\"a\"] := 1;\n"
        "    Console.WriteLine(\"a\" in d);\n"
        "    Console.WriteLine(\"b\" in d);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// CONTROL (boundary): stdlib §4.17's `SortedDictionary<K, V>` conforms to
// the READ-ONLY `IReadOnlyCollection<DictionaryEntry<K, V>>`, and
// `IReadOnlyCollection<T>` declares NO `Contains` (stdlib §4.1) — so
// `SortedDictionary`'s `Contains(key: K)` is the KEYED alias and there is NO
// entry form. `e in sd` is therefore REFUSED, exactly as `sd.Contains(e)` is.
std::string sortedDictionaryProgram() {
    return
        "module M; import System;\n"
        "class C\n"
        "  public static method Main(): int\n"
        "    var sd := new SortedDictionary<string, int>();\n"
        "    sd[\"a\"] := 1;\n"
        "    var other := new Dictionary<string, int>();\n"
        "    other[\"a\"] := 1;\n"
        "    for var e in other do\n"
        "      Console.WriteLine(e in sd);\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end C;\n";
}

// An ERROR-severity diagnostic whose message carries `needle`.
bool hasError(const std::string& program, const char* needle) {
    JitResult r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program RAN TO COMPLETION: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the EXACT expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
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

// A LEAK-oracle row: strict LSan armed, and the program must run clean.
// `expected` is the program's EXACT stdout.
void expectNoLeakExact(const std::string& program,
                        const std::string& expected) {
    JitResult r = runAotChecked(program);
    didNotCrash(r, 0, expected);
    assertNoLeak(r);
}

// A CRASH-oracle row: the program must RUN TO COMPLETION, print `expected`
// and exit 0. A leak row alone cannot prove the absence of a use-after-free
// or a double free (a UAF aborts before LSan prints its summary, so the leak
// row would read as clean).
void expectRunsCleanExact(const std::string& program,
                          const std::string& expected) {
    JitResult r = runAotCheckedLenient(program);
    didNotCrash(r, 0, expected);
}

}  // namespace

// ── THE REPRO ───────────────────────────────────────────────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           the_repro_compiles_and_answers_spec_17_5) {
    // The issue's repro, VERBATIM. On the pre-fix build it was REJECTED (the
    // §5.1 record-to-primitive diagnostic), so `ran` is the assertion that is
    // RED there and GREEN here.
    expectRunsCleanExact(reproProgram(), "x\n");
}

// ── THE ANSWER, NOT JUST THE COMPILATION ───────────────────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           the_entry_answers_true_for_every_entry_spec_4_8) {
    // §4.8: "`Contains(entry)` is `true` iff the key is present **and** the
    // stored value equals `entry.Value`". Every entry of `d` is in `d` — the
    // key is present and the value is the stored one — so both entries are
    // found.
    expectNoLeakExact(intIntProgram(), "2\n");
    expectRunsCleanExact(intIntProgram(), "2\n");
}

// ── THE REFCOUNTED (STRING) FAMILY ──────────────────────────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           the_string_keyed_entry_answers_true_spec_4_8) {
    // The string-keyed family: 100 RUNTIME-PRODUCED keys and values. The
    // reference counts have to balance exactly (the table's own +1 per stored
    // value, the entry's own reference, and the table's scope-end release), or
    // this leaks.
    expectNoLeakExact(stringStringProgram(), "100\nv42\n");
    expectRunsCleanExact(stringStringProgram(), "100\nv42\n");
}

// ── THE TWO NEGATIVE ANSWERS ────────────────────────────────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           an_absent_key_answers_false_spec_4_8) {
    // §4.8's rule has TWO halves and the first is "the key is present": the
    // entry carries key 2, and `d` has no key 2 — so the answer is `false`.
    expectNoLeakExact(missingEntryProgram(), "False\n");
    expectRunsCleanExact(missingEntryProgram(), "False\n");
}

BEZEL_TEST(dictionary_entry_in_operator_10023,
           a_differing_value_answers_false_spec_4_8) {
    // The second half: the key IS present (1), but the stored value (10) is
    // not the entry's own Value (99) — so the answer is `false`. This is the
    // row that separates "the key is there" from "the key AND the value are
    // there": a lowering that only probed for the key would answer `true`.
    expectNoLeakExact(valueMismatchProgram(), "False\n");
    expectRunsCleanExact(valueMismatchProgram(), "False\n");
}

// ── THE NEGATION ────────────────────────────────────────────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           the_negated_membership_answers_false_spec_17_5) {
    // §17.5: "Negated membership is written `not (x in c)` — the parentheses
    // are required because unary `not` binds tighter than the relational
    // `in`". The entry IS in the dictionary, so the negation is `false`.
    expectNoLeakExact(negatedProgram(), "False\n");
    expectRunsCleanExact(negatedProgram(), "False\n");
}

// ── THE LEAK ROW (200 iterations) ───────────────────────────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           two_hundred_iterations_leak_nothing_spec_28_9) {
    // 200 iterations of the probe over a table of runtime-produced strings:
    // a per-probe leak (the entry's borrowed key or value retaining a
    // reference the table never gives back) cannot hide under the sanitizer's
    // noise at this count, and a double release is a use-after-free the
    // crash oracle would see.
    expectNoLeakExact(loopTwoHundredProgram(), "4000\n");
    expectRunsCleanExact(loopTwoHundredProgram(), "4000\n");
}

// ── THE KEYED FORM IS UNCHANGED (control) ───────────────────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           the_keyed_operand_keeps_its_meaning_spec_17_5) {
    // CONTROL (boundary): `k in d` is `d.Contains(k)` — the KEYED overload,
    // a different member from the entry form. The entry arm must not swallow
    // it. RED under the plausible wrong fix that lets the entry arm take the
    // keyed form's operand (the entry struct read as a key: malformed IR).
    expectNoLeakExact(keyedProgram(), "True\nFalse\n");
    expectRunsCleanExact(keyedProgram(), "True\nFalse\n");
}

// ── THE SCOPE RULING: no entry form on SortedDictionary ────────────────────

BEZEL_TEST(dictionary_entry_in_operator_10023,
           sorted_dictionary_declares_no_entry_form_stdlib_4_17) {
    // stdlib §4.17: `SortedDictionary<K, V>: IReadOnlyCollection<DictionaryEntry<
    // K, V>>` — a READ-ONLY collection, and `IReadOnlyCollection<T>` declares
    // NO `Contains` (stdlib §4.1), so its `Contains(key: K)` is the KEYED
    // alias and there is no entry form. `e in sd` is therefore refused, as
    // `sd.Contains(e)` is. CONTROL (boundary): RED under the plausible wrong
    // fix that grants the entry exemption to every Dictionary-family head.
    BEZEL_EXPECT_TRUE(hasError(sortedDictionaryProgram(),
                                "not implicitly convertible"));
    BEZEL_EXPECT_TRUE(hasError(sortedDictionaryProgram(),
                                "DictionaryEntry"));
}
