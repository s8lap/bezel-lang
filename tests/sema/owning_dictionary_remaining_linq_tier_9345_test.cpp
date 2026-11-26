// Sema — fix #9345 / stdlib §4.9 + §5 (v0.359).
//
// THE DEFECT. stdlib §4.9's `OwningDictionary<K, V>` prose is explicit that
// its interface conformance is `IDisposable` only — "not
// `IOwningCollection<DictionaryEntry<K, V>>` … a borrowing entry view over an
// owning dictionary is a separate decision deliberately not taken here …
// Default `for var entry in ownedDict do` iteration is not provided on
// `OwningDictionary<K, V>`" — so NO member of stdlib §5's
// `public extension IEnumerable<T>` block (nor of its `where T: hashable` /
// `where T: IComparable<T>` / `where T: INumber<T>` siblings) has an
// applicable stdlib member on an `OwningDictionary<K, V>`: the receiver
// conforms to neither `IEnumerable<T>` nor any of its supertypes.
//
// The compiler enforced that for the EAGER element-access tier (`First` /
// `Last` / `Single` / `ElementAt` / `ElementAtOrNull`, plus the `*OrNull`
// tier from #9262) and for §5's LAZY tier (#9285: `Take` / `Skip` /
// `TakeWhile` / `SkipWhile` / `Where` / `Select` / `SelectMany` / `OrderBy` /
// `OrderByDescending` / `Distinct`) — but NOT for §5's REMAINING tier, whose
// names the compiler refused with CODEGEN's own implementation-gap wording
// ("`Any` on built-in type `OwningDictionary` produced no value, and no
// dispatch arm emitted any code for this call … #2457") instead of stdlib
// §4.9's rule, the rule that decides the case.
//
// The rows below are the names of that tier, one row each:
//
//   R1  `od.Any()`                      — the issue's own repro, verbatim.
//   R2  `od.Any(lambda(x) => true)`
//   R3  `od.All(lambda(x) => true)`
//   R4  `od.Reverse()`
//   R5  `od.GroupBy(lambda(x) => 1)`
//   R6  `od.Sum(lambda(x) => 1)`
//   R7  `od.Min(lambda(x) => 1)`
//   R8  `od.Max(lambda(x) => 1)`
//   R9  `od.Average(lambda(x) => 1)`
//   R10 `od.Aggregate(0, lambda(acc, x) => acc)`
//   R11 `od.Concat(arr)`
//   R12 `od.Zip(arr, lambda(a, b) => 1)`
//   R13 `od.Union(arr)`
//   R14 `od.Intersect(arr)`
//   R15 `od.Except(arr)`
//   R16 `od.MinOrNull()`                — §5.1's `where T: IComparable<T>` block.
//   R17 `od.MaxOrNull()`                — §5.1's sibling.
//   R18 `od.Sum()`                      — §5.1's `where T: INumber<T>` block.
//   R19 `od2?.Any()`                    — the `?.` SPELLING of R1 (language spec
//       §26.5 rule 2, v0.359: "The outcome is the same for every member
//       access on a value, not only a call … with a `?.` or postfix-`!`
//       receiver read at its underlying non-nullable type"). On the base the
//       `?.` spelling COMPILED (exit 0) with only codegen's #2434
//       zero-initialized-slot degradation warning.
//
//   C1  (green control) `od.GetOrNull("a")` — a REAL §4.9 member — is still
//       admitted and still runs. Red under a wrong fix that rejects the
//       whole receiver instead of §5's operator tier.
//   C2  (green control) `od.Take(1)` — §5's LAZY tier, refused since #9285 —
//       still takes the SAME §4.9 text. Red under a wrong fix that rewords
//       the diagnostic instead of extending the name list.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The issue's literal repro (module P; import System; …), with the member
// call under test swapped in. `Box` carries the value the dictionary owns;
// `od["a"] := new Box()` puts one entry in it.
std::string remainingTierProgram(const char* call) {
    return "module P; import System; "
           "public class Box "
           "  public V: int := 1; "
           "end Box; "
           "public class Program "
           "  public static method Main() "
           "    using var od := new OwningDictionary<string, Box>(); "
           "    od[\"a\"] := new Box(); "
           "    var v := od." + std::string(call) + "; "
           "    Console.WriteLine(\"compiled\"); "
           "  end Main; "
           "end Program;";
}

// The COMBINATION and SET-LIKE rows need an `IEnumerable<T>` ARGUMENT
// (stdlib §5: `Concat(other: IEnumerable<T>)`, `Zip(other: IEnumerable<U>, …)`,
// `Union(other: IEnumerable<T>)`, `Intersect(other: IEnumerable<T>)`,
// `Except(other: IEnumerable<T>)`), so the program declares one.
std::string remainingTierArgProgram(const char* call) {
    return "module P; import System; "
           "public class Box "
           "  public V: int := 1; "
           "end Box; "
           "public class Program "
           "  public static method Main() "
           "    using var od := new OwningDictionary<string, Box>(); "
           "    od[\"a\"] := new Box(); "
           "    using var arr := new Array<Box>(); "
           "    var v := od." + std::string(call) + "; "
           "    Console.WriteLine(\"compiled\"); "
           "  end Main; "
           "end Program;";
}

// The `?.` spelling of the same call: the receiver is a NULLABLE
// `OwningDictionary<string, Box>?` (a null receiver is what makes `?.` the
// spelling it is), and the call is `od2?.M(...)`.
std::string remainingTierNullCondProgram(const char* call) {
    return "module P; import System; "
           "public class Box "
           "  public V: int := 1; "
           "end Box; "
           "public class Program "
           "  public static method Main() "
           "    using var od := new OwningDictionary<string, Box>(); "
           "    od[\"a\"] := new Box(); "
           "    var od2: OwningDictionary<string, Box>? := null; "
           "    var v := od2?." + std::string(call) + "; "
           "    Console.WriteLine(\"compiled\"); "
           "  end Main; "
           "end Program;";
}

}  // namespace

// R1 — the issue's own repro. On the base this was refused with codegen's
// #2457 wording ("`Any` on built-in type `OwningDictionary` produced no
// value, and no dispatch arm emitted any code for this call"); here sema
// refuses it with stdlib §4.9's rule.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           any_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Any()"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Any`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R2 — the predicate form of the quantifier (stdlib §5 declares
// `Any(predicate: (T) -> bool): bool`).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           any_predicate_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Any(lambda(x) => true)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Any`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R3 — the sibling quantifier.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           all_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("All(lambda(x) => true)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `All`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R4 — the lazy ORDERING operator (stdlib §5 declares
// `Reverse(): IEnumerable<T>`).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           reverse_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Reverse()"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Reverse`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R5 — the GROUPING operator (stdlib §5 declares
// `GroupBy<TKey>(key: (T) -> TKey): IEnumerable<IGrouping<TKey, T>>`).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           group_by_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("GroupBy(lambda(x) => 1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `GroupBy`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R6 — the AGGREGATION operator (stdlib §5 declares
// `Sum<U>(selector: (T) -> U): owned U where U: INumber<U>`).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           sum_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Sum(lambda(x) => 1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Sum`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R7 — the sibling aggregation (stdlib §5 declares
// `Min<U>(selector: (T) -> U): U where U: IComparable<U>`).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           min_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Min(lambda(x) => 1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Min`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R8 — the sibling aggregation.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           max_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Max(lambda(x) => 1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Max`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R9 — the sibling aggregation (stdlib §5 declares
// `Average(selector: (T) -> int): double` and its six siblings).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           average_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Average(lambda(x) => 1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Average`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R10 — the fold (stdlib §5 declares
// `Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum`).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           aggregate_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Aggregate(0, lambda(acc, x) => acc)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Aggregate`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R11 — the COMBINATION operator (stdlib §5 declares
// `Concat(other: IEnumerable<T>): IEnumerable<T>`). On the base this call was
// ADMITTED — the program COMPILED (exit 0).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           concat_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierArgProgram("Concat(arr)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Concat`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R12 — the COMBINATION operator with a combiner (stdlib §5 declares
// `Zip<U, R>(other: IEnumerable<U>, combine: (T, U) -> R): IEnumerable<R>`).
// On the base this call was ADMITTED — the program COMPILED (exit 0).
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           zip_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierArgProgram("Zip(arr, lambda(a, b) => 1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Zip`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R13 — the SET-LIKE operator (stdlib §5's `where T: hashable` block declares
// `Union(other: IEnumerable<T>): IEnumerable<T>`). On the base this call
// reached codegen's hash lowering and aborted the compile with "IR
// verification failed (malformed IR emitted)".
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           union_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierArgProgram("Union(arr)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Union`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R14 — the sibling set-like operator.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           intersect_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierArgProgram("Intersect(arr)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Intersect`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R15 — the sibling set-like operator.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           except_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierArgProgram("Except(arr)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Except`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R16 — §5.1's `where T: IComparable<T>` block's no-selector form. On the
// base this call was refused with codegen's #2457 wording.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           min_or_null_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("MinOrNull()"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `MinOrNull`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R17 — §5.1's sibling.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           max_or_null_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("MaxOrNull()"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `MaxOrNull`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R18 — §5.1's `where T: INumber<T>` block's no-selector `Sum()`. On the base
// this call was refused with codegen's #2457 wording.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           sum_no_selector_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Sum()"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Sum`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// R19 — the `?.` SPELLING of R1. Language spec §26.5 rule 2 (v0.359): "The
// outcome is the same for every member access on a value, not only a call …
// with a `?.` or postfix-`!` receiver read at its underlying non-nullable
// type" — and the `?.` call is typed by a SPECULATIVE `.` twin whose report
// is discarded, so on the base the `.` spelling's refusal was rolled back
// with it and the `?.` spelling compiled with only codegen's #2434
// zero-initialized-slot degradation warning.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           null_conditional_any_rejected_with_stdlib_4_9_text) {
    auto r = runAot(remainingTierNullCondProgram("Any()"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Any`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}

// C1 — GREEN CONTROL. A REAL §4.9 member (`GetOrNull`, stdlib §4.9's
// borrowing look-don't-take surface) is still admitted on the same receiver
// and still runs. This row is RED under a wrong fix that rejects the
// receiver wholesale instead of §5's operator tier.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           get_or_null_still_admitted_4_9_surface_unchanged) {
    auto r = runAot(
        "module P; import System; "
        "public class Box "
        "  public V: int := 1; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    using var od := new OwningDictionary<string, Box>(); "
        "    od[\"a\"] := new Box(); "
        "    var v := od.GetOrNull(\"a\"); "
        "    if v = null then Console.WriteLine(\"none\"); "
        "    else Console.WriteLine($\"v {v!.V}\"); end; "
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "v 1\nok\n");
}

// C2 — GREEN CONTROL. §5's LAZY tier, refused since #9285, keeps the SAME
// §4.9 text: this fix EXTENDS the name list, it does not rewrite the
// diagnostic. This row is RED under a wrong fix that rewords the message.
BEZEL_TEST(sema_owning_dictionary_remaining_linq_tier_9345,
           lazy_tier_twin_keeps_the_same_stdlib_4_9_text) {
    auto r = runAot(remainingTierProgram("Take(1)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Take`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
}
