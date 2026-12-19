// Module — #10821 / §14.5 *An argument that bound nothing is still checked*,
// §15.4, §5.1, §2.8.2 clause 2 (v0.363): an IMPORTED generic's
// COLLECTION-LITERAL argument is judged against the SUBSTITUTED parameter
// type, exactly as the one-module call is.
//
// THE RULES.
//   §14.5 (v0.363): "A collection literal there is typed against its
//   substituted parameter type (§15.4 — `[]` at `extra: Array<K>` is an empty
//   `Array<string>`); if that type still contains a free type parameter, the
//   literal has no target."
//   §15.4 (v0.363): "A collection literal has no standalone type. It is
//   well-typed only in a context that provides the target type: a type
//   annotation, or the parameter type of a method call."
//   §5.1 (v0.363): the implicit-conversion rule the per-element check runs.
//   §2.8.2 (v0.361) clause 2: "An external instantiation behaves identically
//   to a same-module instantiation of the same generic at the same arguments."
//
// THE SHAPE (the issue's literal repro). The library declares
//
//     public static method K<T>(xs: Array<T>, y: T): int
//
// and the importer calls `Q10821.K(["a"], 2)`. The collection literal binds
// NOTHING (§14.5 phase 1 — "neither is a collection literal argument, which
// has no standalone type (§15.4), ... it contributes no binding"), so `T` is
// inferred to `int` from the SECOND argument; the SUBSTITUTED signature's
// first parameter is therefore `Array<int>`, and the literal's element — a
// `string` — does not convert to it (§5.1). The ONE-module twin is REFUSED:
// "the collection-literal element has a type that is not implicitly
// convertible to the target type (§5.1)".
//
// THE DEFECT (MEASURED on the base `r30-c1` @ cc5ba6790, on a REAL two-module
// build — `bezelc -c lib.bzl` then `bezelc --import lib.o app.bzl`). Across
// the boundary the call was ADMITTED and RAN (it printed `7`); the same
// divergence held for a `double` element (`[1.5]`), a `bool` element
// (`[true]`) and a dictionary literal's `string` value.
//
// WHY THE IMPORTED CHANNEL HAD NOTHING TO DECIDE. It ran only the
// interface-target arm of §15.4 (fix #5328). The per-element §5.1 check had
// no target to compare with: a collection literal is UNTYPED (§15.4 — it has
// no exprType of its own), so the general per-argument check no-ops on a null
// source, and the element's type was never compared with the substituted
// ELEMENT type at all.
//
// THE FIX. The imported channel's per-argument position runs §15.4's
// collection-literal element check against the SUBSTITUTED formal type — the
// same funnel (`checkCollectionLiteralElementAssignability`) the local channel
// runs at the same position, so the two channels report one rule at one place
// in the same words.
//
// THE ROWS. All three are RED on the base (the `src/` file reverted to the
// base, the test binary rebuilt, `--no-results-cache`): each is ADMITTED by
// the base — and RUNS — where the fix refuses it with the ONE-MODULE
// diagnostic.
//
// The one-module twins of the rows and the ADMITTING twins (a literal whose
// element DOES convert) are NOT gtest rows (lane contract §7: a row that is
// green on the base pins nothing): they travel as conformance-corpus
// candidates in
// /var/tmp/bezel-scratch/r47-m125-10821/probes/corpus-candidates/.

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported library.
//   `Q10821.K` is the ISSUE's shape: `xs: Array<T>` is the collection formal
//     and `y: T` binds `T` from the SECOND argument, so the literal at the
//     first parameter is typed against the SUBSTITUTED `Array<int>`.
//   `Q10821.D` is the DICTIONARY-LITERAL twin: the literal's VALUE sits at
//     `Dictionary<string, T>`, the same rule at the other literal form.
const char* kLib =
    "module L10821; "
    "public static class Q10821 "
    "  public static method K<T>(xs: Array<T>, y: T): int "
    "    return 7; "
    "  end K; "
    "  public static method D<T>(d: Dictionary<string, T>, y: T): int "
    "    return 7; "
    "  end D; "
    "end Q10821;";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10821; "
        "import System; "
        "import L10821; "
        "public class Program10821 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10821;";
    return runAotModules({ModuleSource{"L10821", kLib},
                          ModuleSource{"M10821", mainSrc}},
                         "M10821");
}

// The §5.1 refusal at a collection-literal ELEMENT (or VALUE) position, in the
// house's own words — the report the ONE-MODULE twin draws for the same
// program, and the one the imported channel must draw now.
void refusedByElementConversion(const JitResult& r, const char* position) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    const std::string needle = std::string("the collection-literal ") + position +
                               " has a type that is not implicitly convertible "
                               "to the target type (\xc2\xa7""5.1)";
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, needle.c_str()));
}

}  // namespace

// ROW 1 — the issue's literal repro: a collection literal whose element does
// NOT convert to the SUBSTITUTED element type, at an IMPORTED generic's
// collection formal. `T` is inferred to `int` from the second argument, so
// the literal is typed against `Array<int>` and its `string` element does not
// convert (§5.1).
// Base: ADMITTED — and it RAN (it printed `7`).
BEZEL_TEST(module_imported_generic_collection_literal_10821,
           a_collection_literal_whose_element_does_not_convert_at_an_imported_generics_collection_formal_is_refused_5_1) {
    JitResult r = runMain(
        "    Console.WriteLine(Q10821.K([\"a\"], 2)); ");
    refusedByElementConversion(r, "element");
}

// ROW 2 — the same formal with a `bool` element: §5.1's own list says "there
// is no position carve-out" and "between integers and `bool` is never
// implicit", so the element does not convert either.
// Base: ADMITTED — and it RAN (it printed `7`).
BEZEL_TEST(module_imported_generic_collection_literal_10821,
           a_bool_element_at_an_imported_generics_collection_formal_is_refused_5_1) {
    JitResult r = runMain(
        "    Console.WriteLine(Q10821.K([true], 2)); ");
    refusedByElementConversion(r, "element");
}

// ROW 3 — the DICTIONARY-LITERAL twin: the literal's VALUE sits at
// `Dictionary<string, T>`, so the same §15.4 rule is decided at the other
// literal form (§15.4: "The dictionary literal form `[k1: v1, k2: v2, ...]`
// targets only the built-in `Dictionary<K, V>` and `OwningDictionary<K, V>`").
// Base: ADMITTED — and it RAN (it printed `7`).
BEZEL_TEST(module_imported_generic_collection_literal_10821,
           a_dictionary_literal_whose_value_does_not_convert_at_an_imported_generics_collection_formal_is_refused_5_1) {
    JitResult r = runMain(
        "    Console.WriteLine(Q10821.D([\"k\": \"s\"], 2)); ");
    refusedByElementConversion(r, "value");
}
