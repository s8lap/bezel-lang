// Module — #10648 / §14.5 *Agreement*, §12.9, §2.8.2 clause 1 (v0.362): an
// IMPORTED generic whose type parameter the call's arguments bind to TWO
// DIFFERENT types is REFUSED across a module boundary exactly as it is in one
// module — including the binding §14.5 phase 1 reaches through a §12.9
// ANCESTOR (an `IEnumerable<T>` formal against an `Array<string>` argument).
//
// THE RULES.
//   §2.8.2 clause 1 (v0.361): an imported declaration has the SAME surface as
//   the declaration it was exported from — the module boundary does not change
//   whether a rule applies.
//   §14.5 (v0.362) *Agreement*: "All bindings a type parameter receives —
//   across arguments, lambda returns, and the target — must be the same type.
//   Two different bindings are an inference failure: a compile error naming
//   the type parameter and both types".
//   §14.5 (v0.362) phase 1: "a constructed parameter type `G<P1, …, Pn>`
//   unifies component-wise and invariantly against an argument of the same
//   generic type, or against the unique instantiation of `G` that the
//   argument's type implements or extends (an `Array<int>` argument against
//   `xs: IEnumerable<T>` binds `T` to `int`)".
//   §22.6 stage 3 (v0.361): when none of the candidates applies, the call is
//   an error.
//
// THE SHAPE (the issue's literal repro). The library declares
//
//     public static method F<T>(xs: Array<T>, p: IEnumerable<T>): int
//
// and the importer calls `Q.F(xs, s)` with `xs: Array<Animal>` and
// `s: Array<string>`. The `xs` argument binds `T` to `Animal`; the `s`
// argument reaches the `IEnumerable` instantiation `IEnumerable<string>`, so
// §14.5 phase 1 binds `T` to `string` — TWO DIFFERENT bindings for one type
// parameter, which is an inference failure. The ONE-module twin is rejected
// with the §14.1 / #896 report.
//
// THE DEFECT (MEASURED on the base `r30-c1`). Two gaps, both in sema's
// `resolveMethodOverload` (ExprTypecheck_Calls.cpp):
//   * the LONE-candidate short-circuit (`if (cands.size() == 1) return
//     soleSurvivor(0);`) returns BEFORE the overload grid and therefore
//     BEFORE the §14.5 agreement check, which lives in the grid's
//     undecidable arm — so for a lone candidate NO agreement check ran;
//   * that check's binding recorded NO §12 ancestor reach, so
//     `IEnumerable<T>` against `Array<string>` bound NOTHING and a second,
//     disagreeing binding was invisible.
// The imported channel could not make up for it: `typeCall` binds an IMPORTED
// generic through `unifyReturnAgainstTarget`, which abandons a disagreeing
// substitution SILENTLY. So the cross-module call compiled and printed `2`
// where the one-module twin was refused.
//
// THE FIX. The agreement check is now ONE reading, shared by the lone
// candidate and the undecidable arm, and it binds through the §12.9 ancestor
// walk `unifyArgSubst` runs — so an imported candidate's disagreement is
// reported in the SAME words the local channel reports it in.
//
// THE ROWS.
//   * rows 1 and 2 are RED on the base (the `src/` file reverted, the test
//     binary rebuilt, `--no-results-cache`): the program COMPILES and prints
//     `2`;
//   * row 3 is the ADMITTING TWIN — the same shape, the same ancestor
//     reach, the two arguments AGREEING — and it must still compile and RUN
//     with the same output. A corpus case cannot express it (the corpus
//     runner compiles ONE module), so it is the suite's boundary control; it
//     is RED under a plausible wrong fix — one that rejects every imported
//     generic call whose inference binds a type parameter through the
//     ancestor reach — which the commit body names.
//
// The same-module twins of all three rows are NOT gtest rows (lane contract
// §7: a row that is green on the base pins nothing): the one-module twin of
// rows 1 and 2 is refused on the base and on the fix, and the one-module
// twin of row 3 compiles and runs on both. They travel as
// conformance-corpus candidates:
//   /var/tmp/bezel-scratch/r47-m68-10648/probes/corpus-candidates/

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported library. `Q.F` is the §14.5 phase-1 ancestor-reach shape:
// `xs: Array<T>` binds `T` from the element type, and `p: IEnumerable<T>`
// binds it from the UNIQUE `IEnumerable` instantiation the argument's type
// reaches (§14.5 phase 1).
const char* kLib =
    "module L10648; "
    "public class Animal10648 "
    "  public Name: string := \"a\"; "
    "end Animal10648; "
    "public static class Q10648 "
    "  public static method F<T>(xs: Array<T>, p: IEnumerable<T>): int "
    "    return 2; "
    "  end F; "
    "end Q10648;";

// The same library with a NON-GENERIC overload beside the generic one: the
// candidate set is then two, so the call goes through the overload grid and
// its undecidable arm rather than the lone-candidate short-circuit.
const char* kLibOverloaded =
    "module L10648; "
    "public class Animal10648 "
    "  public Name: string := \"a\"; "
    "end Animal10648; "
    "public static class Q10648 "
    "  public static method F(xs: Array<string>, p: int): int "
    "    return 1; "
    "  end F; "
    "  public static method F<T>(xs: Array<T>, p: IEnumerable<T>): int "
    "    return 2; "
    "  end F; "
    "end Q10648;";

JitResult runMain(const char* lib, const std::string& mainBody) {
    const std::string mainSrc =
        "module M10648; "
        "import System; "
        "import L10648; "
        "public class Program10648 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10648;";
    return runAotModules({ModuleSource{"L10648", lib},
                          ModuleSource{"M10648", mainSrc}},
                         "M10648");
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10648(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The §14.5 *Agreement* refusal, in the house's own words: the type parameter
// is named, and the first binding is named beside it.
void refusedByDisagreeingInference(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "inconsistent type-argument inference: type parameter `T`"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot be bound to both `Animal10648` and a different type"));
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash10648(const JitResult& r, int exitCode,
                       const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10648(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10648(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10648(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ROW 1 — the issue's literal repro: the IMPORTED generic's `T` is bound to
// `Animal` by `xs` and to `string` by `s` (through the `IEnumerable`
// instantiation `s` reaches), so §14.5 *Agreement* refuses the call. The
// ONE-module twin is refused on the base with the SAME words.
// Base: compiles, prints `2`.
BEZEL_TEST(module_imported_generic_agreement_ancestor_reach_10648,
           an_imported_generic_whose_ancestor_reach_binds_t_to_two_types_is_refused_14_5) {
    JitResult r = runMain(
        kLib,
        "    var xs: Array<Animal10648> := [new Animal10648()]; "
        "    var s: Array<string> := [\"a\"]; "
        "    Console.WriteLine(Q10648.F(xs, s)); ");
    refusedByDisagreeingInference(r);
}

// ROW 2 — row 1 with a NON-GENERIC overload beside the generic one: the
// candidate set is two, so the call goes through the overload grid and its
// undecidable arm (the other arm of the same check). The non-generic
// candidate does not apply either (§12.9: `Array` is invariant in its
// element), so no candidate applies and the call is an error (§22.6 stage 3).
// Base: compiles, prints `2`.
BEZEL_TEST(module_imported_generic_agreement_ancestor_reach_10648,
           the_same_refusal_with_a_non_generic_overload_beside_it_14_5) {
    JitResult r = runMain(
        kLibOverloaded,
        "    var xs: Array<Animal10648> := [new Animal10648()]; "
        "    var s: Array<string> := [\"a\"]; "
        "    Console.WriteLine(Q10648.F(xs, s)); ");
    refusedByDisagreeingInference(r);
}

// ROW 3 — the ADMITTING TWIN: the same shape and the same §12.9 ancestor
// reach, with the two arguments AGREEING on the element type. The call must
// still compile and RUN, and print the same output as the one-module twin.
// 200 calls: every call's §28.9 disposal obligation is discharged, and
// LeakSanitizer counts nothing.
BEZEL_TEST(module_imported_generic_agreement_ancestor_reach_10648,
           an_imported_generic_whose_ancestor_reach_agrees_still_compiles_and_runs_14_5) {
    JitResult r = runMain(
        kLib,
        "    for var i in 0..<200 do "
        "      var xs: Array<int> := [1]; "
        "      var s: Array<int> := [2]; "
        "      Console.WriteLine(Q10648.F(xs, s)); "
        "    end for; ");
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "2\n";
    didNotCrash10648(r, 0, expected);
    assertNoLeak10648(r);
}
