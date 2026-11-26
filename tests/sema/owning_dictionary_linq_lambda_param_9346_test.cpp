// Sema — fix #9346 / stdlib §4.9 + §5 (v0.359).
//
// THE DEFECT. stdlib §4.9's `OwningDictionary<K, V>` interface conformance is
// `IDisposable` only — "not `IOwningCollection<DictionaryEntry<K, V>>` … a
// borrowing look-don't-take entry view over an owning dictionary is a
// separate decision deliberately not taken here … Default `for var entry in
// ownedDict do` iteration is not provided on `OwningDictionary<K, V>`" — so
// stdlib §5's `extension IEnumerable<T>` block has no applicable member on
// the receiver, and the receiver has NO element type to give a §5 operator's
// lambda parameter.
//
// The compiler nevertheless fell back to the receiver's KEY type `K` — the
// same answer it gives a collection head (`Array<T>` / `Set<T>` / …), whose
// `genericArgs[0]` IS the element type. For this head `genericArgs[0]` is
// the KEY, so the answer was a category error: the lambda's parameter was
// silently the KEY type, a predicate written against it read the KEYS rather
// than the entries, and a member access on it named the wrong type.
//
// The rows below are the shapes that showed it. Every one of them is
// RED on the base — the base reported the wrong type:
//
//   R1  `od.Select(lambda(x) => x.V)` — the issue's own repro, verbatim.
//   R2  `od.Any(lambda(x) => x.V)`     — §5's quantifier tier.
//   R3  `od.First(lambda(x) => x.V)`   — §5's EAGER element-access tier.
//   R4  `od.Aggregate(0, lambda(acc, x) => x.V)` — the fold's SECOND slot.
//   R5  `od.Where(lambda(x) => x.V)`   — §5's filtering tier.
//   R6  `od2?.Select(lambda(x) => x.V)` — the `?.` SPELLING of R1.
//
//   C1  (green control) the BORROWING sibling `d.Select(lambda(kv) =>
//       kv.Value.V)` on a `Dictionary<string, Box>` still types its
//       parameter as the ENTRY (`DictionaryEntry<K, V>`, stdlib §4.8's
//       `ICollection<DictionaryEntry<K, V>>` conformance) and still runs.
//       Red under a wrong fix that excludes the whole dictionary family, or
//       that types the selector's parameter as the KEY type here too.
//   C2  (green control) `od.GetOrNull("a")` — a REAL §4.9 member — is still
//       admitted and still runs. Red under a wrong fix that rejects the
//       receiver wholesale.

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
std::string lambdaParamProgram(const char* call) {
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

// The `?.` spelling of the same call: the receiver is a NULLABLE
// `OwningDictionary<string, Box>?`.
std::string lambdaParamNullCondProgram(const char* call) {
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

// R1 — the issue's own repro. On the base this reported "string member `.V`
// is not yet supported in codegen" — the compiler looking for `.V` on the
// KEY's `string` — because the selector's parameter was typed as the KEY.
// The receiver has no element type (§4.9), so the parameter is not the KEY
// any more, and the diagnostic the user reads is stdlib §4.9's rule — the
// one that decides the case.
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
           select_lambda_parameter_is_not_the_key_type) {
    auto r = runAot(lambdaParamProgram("Select(lambda(x) => x.V)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Select`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
    // The wrong type is NOT named any more: the parameter is not the KEY.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "string member"));
}

// R2 — the quantifier tier's predicate (stdlib §5 declares
// `Any(predicate: (T) -> bool): bool`).
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
           any_lambda_parameter_is_not_the_key_type) {
    auto r = runAot(lambdaParamProgram("Any(lambda(x) => x.V)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Any`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "string member"));
}

// R3 — the EAGER element-access tier's predicate (stdlib §5 declares
// `First(predicate: (T) -> bool): T`).
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
           first_lambda_parameter_is_not_the_key_type) {
    auto r = runAot(lambdaParamProgram("First(lambda(x) => x.V)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `First`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "string member"));
}

// R4 — the fold's SECOND slot (stdlib §5 declares
// `Aggregate<TAccum>(seed: TAccum, fold: (TAccum, T) -> TAccum): TAccum`).
// The fold's element slot is the same question the single-parameter
// operators ask, and it was the KEY type too.
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
           aggregate_fold_parameter_is_not_the_key_type) {
    auto r = runAot(
        lambdaParamProgram("Aggregate(0, lambda(acc, x) => x.V)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Aggregate`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "string member"));
}

// R5 — the filtering tier's predicate (stdlib §5 declares
// `Where(predicate: (T) -> bool): IEnumerable<T>`).
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
           where_lambda_parameter_is_not_the_key_type) {
    auto r = runAot(lambdaParamProgram("Where(lambda(x) => x.V)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Where`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "string member"));
}

// R6 — the `?.` SPELLING of R1: the `?.` call's receiver is read at its
// underlying non-nullable type (language spec §7.5 rule 2, v0.359), so the
// two spellings answer the parameter-type question identically.
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
           null_conditional_lambda_parameter_is_not_the_key_type) {
    auto r = runAot(lambdaParamNullCondProgram("Select(lambda(x) => x.V)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`OwningDictionary<K, V>` does not expose `Select`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "stdlib §4.9"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "string member"));
}

// C1 — GREEN CONTROL. The BORROWING sibling is unaffected: stdlib §4.8's
// `Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>` conformance gives
// §5's operators the ELEMENT type, so the selector's parameter is the ENTRY
// and the program compiles and runs. This row is RED under a wrong fix that
// excludes the whole dictionary family, or that types the selector's
// parameter as the KEY type here too.
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
           borrowing_dictionary_selector_parameter_is_still_the_entry) {
    auto r = runAot(
        "module P; import System; "
        "public class Box "
        "  public V: int := 1; "
        "end Box; "
        "public class Program "
        "  public static method Main() "
        "    using var b := new Box(); "
        "    var d := new Dictionary<string, Box>(); "
        "    d[\"a\"] := b; "
        "    var v := d.Select(lambda(kv) => kv.Value.V).ToArray(); "
        "    Console.WriteLine($\"{v[0]}\"); "
        "    Console.WriteLine(\"ok\"); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\nok\n");
}

// C2 — GREEN CONTROL. A REAL §4.9 member (`GetOrNull`, stdlib §4.9's
// borrowing look-don't-take surface) is still admitted on the same receiver
// and still runs. This row is RED under a wrong fix that rejects the
// receiver wholesale.
BEZEL_TEST(sema_owning_dictionary_linq_lambda_param_9346,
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
