// Regression tests for issue #9443 — `Math.Min`/`Math.Max`/`Math.Clamp<T>` and
// the NO-selector `IEnumerable<T>.Min()`/`Max()` over an ENUM that declares
// its own `CompareTo`.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * stdlib §2.2 (v0.360) declares
//         public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Max<T>(a: T, b: T): T where T: IComparable<T>;
//         public static method Clamp<T>(value: T, low: T, high: T): T
//                                     where T: IComparable<T>;
//     and fixes what they compute: "Ordering throughout is `T`'s `CompareTo`
//     (§2.8). `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b`
//     otherwise; `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b`
//     otherwise — so a tie returns **`a`** in both".
//   * stdlib §5.1 (v0.360) declares the no-selector form as
//         public extension IEnumerable<T> where T: IComparable<T>
//           public method Min(): T;              // InvalidOperationException if empty
//           public method Max(): T;              // InvalidOperationException if empty
//     so the ORDER there is the ELEMENT's own `IComparable<T>.CompareTo`.
//   * stdlib §2.8 (v0.360) declares `IComparable<T>` and fixes what the ORDER
//     means: "`a.CompareTo(b)` returns a negative number if `a < b`, zero if
//     equal, a positive number if `a > b`."
//   * spec §14.2 *Interface conformance* rule 4 (v0.360) admits an ENUM as
//     that `T`: "T is an enum that lists I (or any interface extending I) in
//     its inheritance clause and declares the matching public members" — and
//     spec §10.5 *Ordering* says the same of an enum: "An enum has no
//     intrinsic ordering. […] An enum that wants an order states it: […]; or,
//     for interface-constrained generics such as `Sort` and `OrderBy`, by
//     implementing `IComparable<E>` as above."
//
// THE DEFECT (MEASURED on the base, r30-c1 @ 515a07446, with the issue's own
// repro — an enum whose `CompareTo` REVERSES the ordinal order).
//
//   * The ORDER was the enum's ORDINAL: the program printed `Math.Min 0 Math
//     Max 2` / `Enumerable.Min 0 Max 2` where the `CompareTo` order answers
//     `Math.Min 2 Math.Max 0` / `Enumerable.Min 2 Max 0`.
//   * The enum's own `CompareTo` was NEVER called.
//
// The defect sites were both in `src/codegen/LlvmBackend_Calls.cpp`: the
// `Math` block's `Min`/`Max`/`Clamp` arms and
// `Emitter::tryLowerCollectionInstanceCall`'s no-selector `Min`/`Max` arm. An
// enum lowers to its UNDERLYING INTEGER (§10.3, CG24/CG30), so the INTEGER
// arm won in both places and the comparison was the ORDINAL. The
// `Array<T>.Sort()` / `Sorted()` family already had the enum arm (fix #8652,
// `buildEnumCompareToThunk`) and the SELECTOR `Min`/`Max` gained one in fix
// #9459; the two spellings this issue names had none.
//
// ⇒ EVERY ROW HERE IS POSITIVE AND RED ON THE BASE: the program must COMPILE,
// RUN and PRINT the expected values. A refusal, a wrong order and a crash are
// all observed as a FAILURE of the row.
//
// ⚠ THE LAST ROW IS NO LONGER A CONTROL (fix #9471, spec §14.2 *Interface
// conformance* rule 4 / §10.5, v0.360): the enum that declares NO
// `CompareTo` does not satisfy stdlib §5.1's `T: IComparable<T>`, so the
// call is REFUSED at the call instead of answering by the ORDINAL. That row
// is now a REJECT row (RED on the base), and the suite's named boundary
// control is the leak-looped admitting twin in
// `tests/sema/minmax_enum_icomparable_9471_test.cpp`. The companion shape and
// the deciding spec sentences are in the lane's `corpus-candidates/`
// directory.
//
// New tests use the `runAot` oracle only (the in-process JIT harness is
// deprecated); the memory-safety leg uses the checked oracle
// (`runAotChecked`), so the generated code is compiled with AddressSanitizer
// and LeakSanitizer counts the loop's allocations.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own enum, VERBATIM from #9443's repro: an enum whose `CompareTo`
// REVERSES the declaration order (`CompareTo` says "this is GREATER than
// other" exactly when this ordinal is SMALLER). So the order the enum's own
// `CompareTo` defines is `210` — `High` < `Medium` < `Low` — and the ORDINAL
// order `012` disagrees with it.
//
// (The same reversing enum is the one fix #8652's `Array<T>.Sort()` rows and
// fix #9459's SELECTOR `Min`/`Max` rows use, so the three families are
// measured against ONE order and cannot drift apart.)
const char* kPrio =
    "module M;\n"
    "enum Prio: IComparable<Prio>\n"
    "  Low, Medium, High;\n"
    "\n"
    "  public method CompareTo(other: Prio): int =>\n"
    "    (if int(this) < int(other) then 1\n"
    "     elif int(this) > int(other) then -1\n"
    "     else 0);\n"
    "end Prio;\n";

// The issue's own element sequence: Low (ordinal 0), High (ordinal 2),
// Medium (ordinal 1).
const char* kPrioFill =
    "    using var a := new Array<Prio>(3, Prio.Low);\n"
    "    a[0] := Prio.Low; a[1] := Prio.High; a[2] := Prio.Medium;\n";

// A SECOND enum whose `CompareTo` TIES two DISTINCT members: `Low` and `Mid`
// compare EQUAL (0) in both directions, while `High` stays below them. The
// ORDINAL separates `Low` from `Mid`, so the tie rule stdlib §2.2 states —
// "a tie returns **`a`** in both" — is observable: `Math.Min(Band.Mid,
// Band.Low)` must answer `Mid` (the FIRST argument), where the ordinal order
// answers `Low`.
const char* kBand =
    "module M;\n"
    "enum Band: IComparable<Band>\n"
    "  Low, Mid, High;\n"
    "\n"
    "  public method CompareTo(other: Band): int =>\n"
    "    (if int(this) = int(other) then 0\n"
    "     elif int(this) < 2 and int(other) < 2 then 0\n"
    "     elif int(this) < int(other) then 1\n"
    "     else -1);\n"
    "end Band;\n";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) {
        text += d.message;
        text += '\n';
    }
    return text;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void expectClean(const JitResult& r, int exitCode, const std::string& text) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, text);
    assertNoLeak(r);
}

}  // namespace

// ── Row 1: THE ISSUE'S OWN REPRO, verbatim ──────────────────────────────────
// stdlib §2.2 / §5.1 / §2.8, spec §10.5 / §14.2 rule 4: every spelling of
// the comparison orders by the enum's OWN `CompareTo`.
//
// MEASURED on the base: the program printed `Math.Min 0 Math.Max 2` /
// `Enumerable.Min 0 Max 2` (the ORDINAL).
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           the_issues_own_repro_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    kPrioFill +
                    "    Console.WriteLine(\"Math.Min \" + "
                    "int(Math.Min<Prio>(Prio.Low, Prio.High)).ToString() + "
                    "\" Math.Max \" + "
                    "int(Math.Max<Prio>(Prio.Low, Prio.High)).ToString());\n"
                    "    Console.WriteLine(\"Enumerable.Min \" + "
                    "int(a.Min()).ToString() + \" Max \" + "
                    "int(a.Max()).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "Math.Min 2 Math.Max 0\nEnumerable.Min 2 Max 0\n");
}

// ── Row 2: `Math.Min` alone ─────────────────────────────────────────────────
// stdlib §2.2 states the `Min` rule:
// "`Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise".
// `Prio.Low.CompareTo(Prio.High)` is 1 (the reversing order), so the answer is
// `Prio.High` — the ORDINAL answers `Prio.Low`.
//
// MEASURED on the base: the program printed `0`.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           math_min_over_an_enum_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    Console.WriteLine("
                    "int(Math.Min<Prio>(Prio.Low, Prio.High)).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// ── Row 3: `Math.Max` alone ─────────────────────────────────────────────────
// stdlib §2.2 states the `Max` rule:
// "`Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise".
// `Prio.Low.CompareTo(Prio.High)` is 1, so the answer is `Prio.Low` — the
// ORDINAL answers `Prio.High`.
//
// MEASURED on the base: the program printed `2`.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           math_max_over_an_enum_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    Console.WriteLine("
                    "int(Math.Max<Prio>(Prio.Low, Prio.High)).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0\n");
}

// ── Row 4: `Math.Clamp` alone ───────────────────────────────────────────────
// stdlib §2.2: "`Clamp(value, low, high)` returns `low` when `value` compares
// less than `low`, `high` when it compares greater than `high`, and `value`
// otherwise". In the enum's own (reversed) order `High` < `Medium` < `Low`,
// so `Medium` lies BETWEEN `High` and `Low` and the answer is the VALUE —
// the ORDINAL reads `Medium` as outside `[High, Low]` and answers `High`.
//
// MEASURED on the base: the program printed `2`.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           math_clamp_over_an_enum_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    Console.WriteLine(int(Math.Clamp<Prio>("
                    "Prio.Medium, Prio.High, Prio.Low)).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// ── Row 5: the no-selector `Array<T>.Min()` ─────────────────────────────────
// stdlib §5.1: the no-selector `Min()` is `where T: IComparable<T>`, so the
// ORDER is the ELEMENT's own `CompareTo`. The smallest element by that order
// is `Prio.High` — the ORDINAL's smallest is `Prio.Low`.
//
// MEASURED on the base: the program printed `0`.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           array_min_without_a_selector_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    kPrioFill +
                    "    Console.WriteLine(int(a.Min()).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2\n");
}

// ── Row 6: the no-selector `Array<T>.Max()` ─────────────────────────────────
// The sibling of row 5: the largest element by the enum's own order is
// `Prio.Low` — the ORDINAL's largest is `Prio.High`.
//
// MEASURED on the base: the program printed `2`.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           array_max_without_a_selector_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    kPrioFill +
                    "    Console.WriteLine(int(a.Max()).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0\n");
}

// ── Row 7: a LAZY source ────────────────────────────────────────────────────
// stdlib §5's `Where` is LAZY ("All are lazy unless documented otherwise"),
// so the terminal reads a materialized snapshot of the filtered sequence —
// and the ORDER of that snapshot is the element's own `CompareTo` all the
// same. The filtered set is `{High, Medium}`, whose LARGEST element by the
// enum's own order is `Medium` — the ORDINAL's largest is `High`.
//
// MEASURED on the base: the program printed `2`.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           lazy_where_source_max_orders_by_the_enums_own_compare_to) {
    auto r = runAot(std::string(kPrio) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    kPrioFill +
                    "    Console.WriteLine(int(a.Where("
                    "lambda(x) => not (x = Prio.Low)).Max()).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// ── Row 8: a TIE between two DISTINCT elements ──────────────────────────────
// stdlib §2.2's tie rule for `Min` and `Max`:
// "`Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
// `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise — so a
// tie returns **`a`** in both". `Band.Mid` and
// `Band.Low` TIE (their `CompareTo` is 0 in both directions), and the
// ORDINAL separates them — so the tie rule is observable: both calls answer
// `Mid` (the FIRST argument), where the ordinal answers `Low` for `Min`.
//
// MEASURED on the base: the program printed `0` / `1`.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           tie_between_two_distinct_elements_returns_the_first_argument) {
    auto r = runAot(std::string(kBand) +
                    "public class Program\n"
                    "  public static method Main(): int\n"
                    "    Console.WriteLine("
                    "int(Math.Min<Band>(Band.Mid, Band.Low)).ToString());\n"
                    "    Console.WriteLine("
                    "int(Math.Max<Band>(Band.Mid, Band.Low)).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n1\n");
}

// ── Row 9: the MEMORY-SAFETY / LEAK leg, under the checked oracle ───────────
// The issue's own repro, looped 200× so the dispatch's ABI (an enum's
// `CompareTo` takes the enum VALUE as `this` — CG30 / §10.3 — and its one
// operand BY VALUE) is exercised hundreds of times and a leak or a
// use-after-free in it is not a one-shot accident the sanitizer can miss
// (CLAUDE.md, *Test and oracle rules*: "one-shot leak repros (loop 50–500×)").
//
// The row pins the ORDER as well as the memory: the base's ordinal order
// fails the stdout assertion, so the row is RED on the base.
//
// MEASURED on the base: the program printed the ORDINAL's answers
// (`0` / `2` / `0` / `2`).
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           enum_minmax_clamp_over_200_iterations_leaks_nothing) {
    auto r = runAotChecked(std::string(kPrio) +
                           "public class Program\n"
                           "  public static method Main(): int\n" +
                           kPrioFill +
                           "    var mathMin := 0;\n"
                           "    var mathMax := 0;\n"
                           "    var seqMin := 0;\n"
                           "    var seqMax := 0;\n"
                           "    for var i in 0..<200 do\n"
                           "      mathMin := int(Math.Min<Prio>(Prio.Low, Prio.High));\n"
                           "      mathMax := int(Math.Max<Prio>(Prio.Low, Prio.High));\n"
                           "      seqMin := int(a.Min());\n"
                           "      seqMax := int(a.Max());\n"
                           "    end for;\n"
                           "    Console.WriteLine(mathMin.ToString());\n"
                           "    Console.WriteLine(mathMax.ToString());\n"
                           "    Console.WriteLine(seqMin.ToString());\n"
                           "    Console.WriteLine(seqMax.ToString());\n"
                           "    return 0;\n"
                           "  end Main;\n"
                           "end Program;\n");
    expectClean(r, 0, "2\n0\n2\n0\n");
}

// ── Row 10: THE CONTROL — FLIPPED by fix #9471 (RED on the base) ─────────────
// The SAME shape — a no-selector `Min()`/`Max()` over an ENUM element — but
// the enum declares NO `CompareTo` at all.
//
// ⚠ BEHAVIOUR FLIP (fix #9471, spec §14.2 *Interface conformance* rule 4 /
// §10.5 *Ordering*, v0.360). This row USED to pin the OLD ADMISSION: the
// program compiled and ran, and printed `0` / `2` — the ORDINAL order. It now
// pins the REFUSAL: stdlib §5.1 declares the no-selector form as
//     public extension IEnumerable<T> where T: IComparable<T>
//       public method Min(): T;  public method Max(): T;
// and spec §14.2 rule 4 admits an enum only when it "lists I (or any
// interface extending I) in its inheritance clause and declares the matching
// public members", so an enum that states no order does NOT satisfy the
// bound, and spec §10.5 says why: "An enum has no intrinsic ordering. […] An
// enum that wants an order states it".
//
// The enum lists NO interface: since #9398 an enum that lists
// `IComparable<Self>` without declaring the matching public member is
// REJECTED (§10.5 / §14.2 rule 4 / §11.2), so the fixture that keeps this row
// alive declares the interface-free enum (the same fixture change the #9459
// control got).
//
// MEASURED on the base (r30-c1 @ aba40331b): the program compiled and ran
// (exit 0) and printed `0` / `2`. On the tip it is REJECTED, with the
// diagnostic on the CALL's line (the `Min()` call is on line 9 and the
// `Max()` call on line 10).
//
// The row is now RED on the base (it asserts a refusal the base does not
// make), so it is no longer this suite's green boundary control — the
// admitting twin (an enum that DOES declare `CompareTo`) is in the lane's
// `corpus-candidates/` directory, and the leak-looped twin is the named
// boundary control of `tests/sema/minmax_enum_icomparable_9471_test.cpp`.
//
// The companion shape (an enum that LISTS `IComparable<Self>` but declares no
// `CompareTo`) and the §10.5 reading it decides are in the lane's
// `corpus-candidates/` directory.
BEZEL_TEST(math_minmax_clamp_enum_compareto_9443,
           enum_without_a_compare_to_is_rejected_spec_5_1) {
    const char* kNoCompareTo =
        "module M;\n"
        "enum Prio\n"
        "  Low, Medium, High;\n"
        "end Prio;\n";
    auto r = runAot(std::string(kNoCompareTo) +
                    "public class Program\n"
                    "  public static method Main(): int\n" +
                    kPrioFill +
                    "    Console.WriteLine(int(a.Min()).ToString());\n"
                    "    Console.WriteLine(int(a.Max()).ToString());\n"
                    "    return 0;\n"
                    "  end Main;\n"
                    "end Program;\n");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "Min() without a selector requires the element type to implement "
        "IComparable<T> (stdlib §5.1 / §14.2 / #1198 / #9471)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r,
        "Max() without a selector requires the element type to implement "
        "IComparable<T> (stdlib §5.1 / §14.2 / #1198 / #9471)"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "Prio does not implement IComparable<T>"));
}
