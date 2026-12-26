// Module — #11530 / §9.7, §28.3, §15.4, §2.8.3 rule 4 (v0.377): a
// COLLECTION LITERAL at an IMPORTED record's positional field is judged by
// §9.7's borrow-lifetime rule, exactly as the ONE-MODULE twin is.
//
// THE RULES.
//   §9.7 (v0.377): "A borrow-bearing record may not be constructed from a
//   temporary bound to one of its borrow-carrying fields …"; a record whose
//   field holds a heap collection IS borrow-bearing (the collection's storage
//   is borrowed by the record).
//   §28.3 (v0.377): the borrow-lifetime rule the §9.7 refusal reports.
//   §15.4 (v0.377): "A collection literal has no standalone type. It is
//   well-typed only in a context that provides the target type" — the
//   record's positional field type is that context, so the literal IS well
//   typed, and the §9.7 question is then asked of it.
//   §2.8.3 rule 4 (v0.377): "the program types the same way whichever
//   artifact declared the type" — the cross-module half of that rule.
//
// THE SHAPE (the issue's literal repro). The library declares
//
//     public record Bag11530(Items: Array<int>, N: int);
//
// and the importer writes `new Bag11530([10, 20, 30], 5)`. The literal is a
// TEMPORARY (§9.7: a literal is not a place), so the one-module twin is
// REFUSED:
//
//   main.bzl:7:14: a borrow-bearing record may not be constructed from a
//   temporary bound to its borrow-carrying field `Items` — the temporary's
//   lifetime ends at this construction expression, so the record would
//   immediately outlive that borrow's source (a dangling borrow); bind the
//   source to a named local whose scope outlives the record and pass that
//   (§9.7 / §28.3 borrow-lifetime rule)
//
// THE DEFECT (MEASURED on the base `r49-m120-xliteral` @ f8446fa63, on a REAL
// two-module build — `bezelc -c lib.bzl -o lib.o` then
// `bezelc --import lib.o main.bzl -o main.elf`). Across the boundary the
// construction was ADMITTED, with only an internal warning ("lowerLocalDecl's
// initializer expression failed to lower to a value for this local's slot
// (degraded to a zero-initialized value) — #2434"), and the record's field
// then read 0 — the literal was LOST.
//
// WHY THE IMPORTED HALF HAD NOTHING TO DECIDE.
// `MethodOwnership::fieldTypeIsBorrowCarrying` (src/ownership/
// Ownership_Checks.cpp) recognises a builtin heap collection by reading the
// field type's NAME, and it read it from `ft->astNode->name->parts.back()`.
// An IMPORTED field's TypeRef is reconstructed from the dependency's metadata
// (§2.5) and carries NO `astNode` — the loader puts the type's name in
// `importedName` instead — so the read answered "not a borrow-carrying field"
// for EVERY imported field of a builtin collection type, and §9.7's refusal
// never fired across the module boundary.
//
// THE FIX. The name is read through `sema::namedTypeSimpleName` — the ONE
// reader of a Named TypeRef's simple name (declaration name / imported name /
// alias-resolved head / syntactic head) — so the predicate asks the same
// question of a local and an imported field type. The collection-name SET is
// unchanged.
//
// THE ROWS. Both are RED on the base (the `src/` file reverted to the base,
// the test binary rebuilt, `--no-results-cache`): each is ADMITTED by the
// base — and the literal is LOST — where the fix refuses it with the
// ONE-MODULE diagnostic.
//
// The one-module twins of the rows and the ADMITTING twin (the same record
// built from a NAMED LOCAL, which §9.7 accepts) are NOT gtest rows (lane
// contract §7: a row that is green on the base pins nothing): they travel as
// conformance-corpus candidates in
// /var/tmp/bezel-scratch/r49-m120-xliteral/probes/corpus-candidates/.

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported library.
//   `Bag11530` is the ISSUE's shape: an `Array<int>` positional field, the
//     builtin heap collection §9.7 names.
//   `DictBag11530` is the DICTIONARY twin: the same rule at the other
//     builtin collection whose literal form is `[k: v]`.
const char* kLib =
    "module L11530; "
    "import System; "
    "import System.Collections.Generic; "
    "public record Bag11530(Items: Array<int>, N: int); "
    "public record DictBag11530(Items: Dictionary<string, int>, N: int);";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M11530; "
        "import System; "
        "import L11530; "
        "public class Program11530 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program11530;";
    return runAotModules({ModuleSource{"L11530", kLib},
                          ModuleSource{"M11530", mainSrc}},
                         "M11530");
}

// The §9.7 refusal, in the house's own words — the report the ONE-MODULE twin
// draws for the same program, and the one the imported channel must draw now.
// The field name is checked too, so another reject cannot satisfy the row.
void refusedByBorrowLifetime(const JitResult& r, const char* field) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "a borrow-bearing record may not be constructed from a temporary"));
    const std::string fieldNeedle =
        std::string("borrow-carrying field `") + field + "`";
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, fieldNeedle.c_str()));
}

}  // namespace

// ROW 1 — the issue's literal repro: a collection literal at an IMPORTED
// record's `Array<int>` positional field. The literal is a temporary, so §9.7
// refuses the construction.
// Base: ADMITTED — and the literal was LOST (the field read 0).
BEZEL_TEST(module_imported_record_collection_literal_11530,
           a_collection_literal_at_an_imported_records_array_field_is_refused_9_7) {
    JitResult r = runMain(
        "    var b := new Bag11530([10, 20, 30], 5); "
        "    Console.WriteLine(b.Items.Count); ");
    refusedByBorrowLifetime(r, "Items");
}

// ROW 2 — the DICTIONARY twin: the same rule at the other builtin collection
// whose literal form is `[k: v]` (§15.4: "The dictionary literal form
// `[k1: v1, k2: v2, ...]` targets only the built-in `Dictionary<K, V>`").
// Base: ADMITTED — and the literal was LOST.
BEZEL_TEST(module_imported_record_collection_literal_11530,
           a_dictionary_literal_at_an_imported_records_dictionary_field_is_refused_9_7) {
    JitResult r = runMain(
        "    var b := new DictBag11530([\"k\": 1], 5); "
        "    Console.WriteLine(b.Items.Count); ");
    refusedByBorrowLifetime(r, "Items");
}
