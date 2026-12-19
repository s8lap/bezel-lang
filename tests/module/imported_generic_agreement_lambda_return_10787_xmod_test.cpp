// Module — #10787 / §14.5 *Agreement* + phase 2, §2.8.2 clause 1 (v0.363):
// an IMPORTED generic whose type parameter a LAMBDA'S RETURN binds to a
// SECOND type is REFUSED across a module boundary exactly as it is in one
// module — the phase-2 binding reaches the imported channel.
//
// THE RULES.
//   §2.8.2 clause 1 (v0.361): an imported declaration has the SAME surface as
//   the declaration it was exported from — the module boundary does not change
//   whether a rule applies.
//   §14.5 (v0.363) phase 1: "a function-typed parameter unifies
//   component-wise — each parameter slot against the argument's slot in
//   order, the return slot against the return slot — and only against a
//   function type of the SAME parameter count".
//   §14.5 (v0.363) phase 2: "the lambda's inferred return type then unifies
//   against the function type's return position, binding type parameters
//   still free".
//   §14.5 (v0.363) *Agreement*: "All bindings a type parameter receives —
//   across arguments, lambda returns, and the target — must be the same type.
//   Two different bindings are an inference failure: a compile error naming
//   the type parameter and both types".
//   §14.5 (v0.363) *Failure diagnostics*: the conflicting inference's report
//   is "type parameter `T` cannot be bound to both `int` and `long` — all
//   arguments for a type parameter must agree; write explicit type
//   arguments".
//
// THE SHAPE (the issue's literal repro). The library declares
//
//     public static method F<T>(xs: Array<T>, f: (T) -> T): int
//
// and the importer calls `Q.F(xs, lambda(x) => "s")` with `xs: Array<int>`.
// The `xs` argument binds `T` to `int` (phase 1); the LAMBDA's inferred
// return type `string` binds `T` to `string` (phase 2) — TWO DIFFERENT
// bindings for one type parameter, which is an inference failure. The
// ONE-module twin is refused with the §14.5 agreement report.
//
// THE DEFECT (MEASURED on the base `r30-c1`). The §14.5 *Agreement* check
// (ExprTypecheck_Calls.cpp's shared `candidateAgreementConflict`) bound
// nothing through a function-typed formal or argument — a lambda's RETURN is
// phase 2's — so the phase-2 binding was INVISIBLE to it. The imported
// channel could not make up for it: `typeCall` binds an IMPORTED generic
// through `unifyReturnAgainstTarget`, which binds nothing through a
// function-typed formal and abandons a disagreeing substitution SILENTLY. So
// the cross-module call COMPILED and printed `2` where the one-module twin
// is refused.
//
// THE FIX. The shared agreement check binds a function-typed formal's slots
// for the IMPORTED channel: the parameter slots (phase 1) and, for a
// lambda-literal argument, the RETURN slot (phase 2) — in §14.5's phase
// order, so the report names the same FIRST binding the one-module path
// names. A LOCAL candidate's own unification already makes these bindings and
// reports the disagreement in the same words, so the local path's diagnostics
// and its candidate selection are untouched.
//
// THE ROWS.
//   * rows 1, 2 and 3 are RED on the base (the `src/` file reverted, the
//     test binary rebuilt, `--no-results-cache`): the agreement report is
//     ABSENT — the program is admitted (rows 1 and 3) or refused for another
//     reason (row 2);
//   * row 4 is the ADMITTING TWIN — the same shape, the two bindings
//     AGREEING — and it must still compile and RUN with the same output. A
//     corpus case cannot express it (the corpus runner compiles ONE module),
//     so it is the suite's boundary control; it is RED under a plausible
//     wrong fix — one that refuses every imported generic call whose
//     inference binds a type parameter through a function-typed formal —
//     which the commit body names.
//
// The one-module twins of the rows are NOT gtest rows (lane contract §7: a
// row that is green on the base pins nothing): the one-module twin of rows 1
// to 3 is refused on the base and on the fix, and the one-module twin of row
// 4 compiles and runs on both. They travel as conformance-corpus
// candidates:
//   /var/tmp/bezel-scratch/r47-m91-10787/probes/corpus-candidates/

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported library. `Q.F` is the §14.5 phase-2 shape: `xs: Array<T>`
// binds `T` from the element type (phase 1), and the lambda argument's
// INFERRED RETURN TYPE binds it from the formal's return position (phase 2).
// `Q.G` is the same shape with the type parameter reached through a NESTED
// constructed type (`Array<Array<T>>`).
// `Q.IdentStr` / `Q.IdentInt` are the METHOD-GROUP (method reference,
// §27.6) arguments: a reference formed against the formal's target.
// `Q.H` is the same phase-2 shape with a BARE `T` first argument — the
// admitting twin's callee (see row 4).
const char* kLib =
    "module L10787; "
    "public static class Q10787 "
    "  public static method F<T>(xs: Array<T>, f: (T) -> T): int "
    "    return 2; "
    "  end F; "
    "  public static method G<T>(xs: Array<Array<T>>, f: (T) -> T): int "
    "    return 2; "
    "  end G; "
    "  public static method H<T>(x: T, f: (T) -> T): int "
    "    return 2; "
    "  end H; "
    "  public static method IdentStr(s: string): string "
    "    return s; "
    "  end IdentStr; "
    "  public static method IdentInt(i: int): int "
    "    return i; "
    "  end IdentInt; "
    "end Q10787;";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10787; "
        "import System; "
        "import L10787; "
        "public class Program10787 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10787;";
    return runAotModules({ModuleSource{"L10787", kLib},
                          ModuleSource{"M10787", mainSrc}},
                         "M10787");
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10787(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The §14.5 *Agreement* refusal, in the house's own words: the type parameter
// is named, and the FIRST binding is named beside it. The first binding is
// `int` — the phase-1 binding from the `xs` argument — because §14.5's
// phases run in order (phase 1 completes over ALL the arguments before phase
// 2 starts), so the phase-2 binding can only DISAGREE with it.
void refusedByDisagreeingInference(const JitResult& r,
                                    const std::string& paramName) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    const std::string needle =
        "inconsistent type-argument inference: type parameter `" + paramName +
        "`";
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, needle.c_str()));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "cannot be bound to both `int` and a different type"));
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash10787(const JitResult& r, int exitCode,
                       const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10787(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10787(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10787(r);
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
// `int` by `xs` and to `string` by the LAMBDA's inferred return type (phase
// 2), so §14.5 *Agreement* refuses the call. The ONE-module twin is refused
// on the base with the SAME words.
// Base: compiles, prints `2`.
BEZEL_TEST(module_imported_generic_agreement_lambda_return_10787,
           an_imported_generic_whose_lambda_return_binds_t_to_a_second_type_is_refused_14_5) {
    JitResult r = runMain(
        "    var xs: Array<int> := [1]; "
        "    Console.WriteLine(Q10787.F(xs, lambda(x) => \"s\")); ");
    refusedByDisagreeingInference(r, "T");
}

// ROW 2 — the METHOD-GROUP argument (§27.6): a method reference formed
// against the formal's target binds `T` from the referenced method's own
// signature — `IdentStr` is `(string) -> string`, so `T` is bound to
// `string` where `xs` bound it to `int`. The ONE-module twin is refused with
// the §14.5 agreement report on the base.
// Base: refused, but with the §5.1 conversion report only — the §14.5
// agreement report is ABSENT.
BEZEL_TEST(module_imported_generic_agreement_lambda_return_10787,
           an_imported_generic_whose_method_reference_binds_t_to_a_second_type_is_refused_14_5) {
    JitResult r = runMain(
        "    var xs: Array<int> := [1]; "
        "    Console.WriteLine(Q10787.F(xs, Q10787.IdentStr)); ");
    refusedByDisagreeingInference(r, "T");
}

// ROW 3 — the NESTED generic: the type parameter is reached through a
// NESTED constructed type (`Array<Array<T>>` against `Array<Array<int>>`),
// so the phase-1 binding is `int` and the lambda's phase-2 binding is
// `string` — two different bindings for one type parameter.
// The ONE-module twin is refused with the §14.5 agreement report on the base.
// Base: compiles, prints `2`.
BEZEL_TEST(module_imported_generic_agreement_lambda_return_10787,
           an_imported_generic_whose_nested_type_argument_binds_t_to_a_second_type_is_refused_14_5) {
    JitResult r = runMain(
        "    var xs: Array<Array<int>> := [[1]]; "
        "    Console.WriteLine(Q10787.G(xs, lambda(x) => \"s\")); ");
    refusedByDisagreeingInference(r, "T");
}

// ROW 4 — the ADMITTING TWIN: the same §14.5 phase-2 shape, the two
// bindings AGREEING (the phase-1 binding from the first argument and the
// lambda's inferred return type are both `int`). The call must still compile
// and RUN, and print the same output as the one-module twin.
// 200 calls: a closure is formed per call, and LeakSanitizer counts nothing.
//
// The callee is `Q.H` — the same function-typed formal, with a BARE `T`
// first argument — so that the row's program allocates no collection: a
// generic method that takes a collection parameter does NOT discharge that
// collection's disposal obligation (MEASURED, pre-existing, and not this
// fix's — the LOCAL channel leaks a per-iteration array the same way), so an
// array would make this row pin that pre-existing leak instead of the
// agreement rule. The ISSUE's own shape (`Q.F`, with the `Array<T>`
// argument) is pinned by rows 1 to 3, and its agreeing twin travels as a
// conformance-corpus candidate.
//   /var/tmp/bezel-scratch/r47-m91-10787/probes/leak_*.bzl
BEZEL_TEST(module_imported_generic_agreement_lambda_return_10787,
           an_imported_generic_whose_lambda_return_agrees_still_compiles_and_runs_14_5) {
    JitResult r = runMain(
        "    var k: int := 1; "
        "    for var i in 0..<200 do "
        "      Console.WriteLine(Q10787.H(k, lambda(x) => k)); "
        "    end for; ");
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "2\n";
    didNotCrash10787(r, 0, expected);
    assertNoLeak10787(r);
}
