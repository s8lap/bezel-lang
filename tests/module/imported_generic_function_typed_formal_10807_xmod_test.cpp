// Module — #10807 / §14.5 phase 1, §22.6 step 3, §2.8.2 clause 2 (v0.363):
// an IMPORTED generic's FUNCTION-TYPED FORMAL is judged against the
// SUBSTITUTED signature, exactly as the one-module call is.
//
// THE RULES.
//   §14.5 (v0.363) phase 1: "Conversions get their say afterward, argument by
//   argument, at the §22.6 applicability check against the substituted
//   signature."
//   §22.6 (v0.363) step 3: "Applicability over the (substituted) signatures."
//   §2.8.2 (v0.361) clause 2: "An external instantiation behaves identically
//   to a same-module instantiation of the same generic at the same arguments."
//   §14.5 (v0.363) phase 1: "a function-typed parameter unifies
//   component-wise — each parameter slot against the argument's slot in
//   order, the return slot against the return slot — and only against a
//   function type of the SAME parameter count".
//   §5.1 (v0.363): the implicit-conversion rule the per-argument check runs.
//
// THE SHAPE (the issue's literal repro). The library declares
//
//     public static method F<T>(xs: Array<T>, f: (T) -> int): int
//
// and the importer calls `Q10807.F(xs, Q10807.IdentInt)` with `xs: Array<int>`
// and `Q10807.IdentInt : (int) -> int` — an AGREEING method group (§27.6).
// The `xs` argument binds `T` to `int` (phase 1); the SUBSTITUTED signature's
// function-typed formal is therefore `(int) -> int`, and the argument
// converts to it. The ONE-module twin compiles and prints `2`.
//
// THE DEFECT (MEASURED on the base `r30-c1` @ d8a03919d). Two gaps, both in
// the IMPORTED channel:
//
//   * the imported channel's phase-1 binder (`unifyReturnAgainstTarget`, the
//     TypeRef-side twin of the local channel's `unifyArgSubst`) demanded a
//     DECLARATION on both sides of a constructed type, and an IMPORTED
//     built-in head (`Array`) has none — so `T` was NEVER bound from the
//     `Array<int>` argument (the imported call's own type stayed the unbound
//     `T`, rendered `?`);
//   * the imported channel's per-argument §5.1 check judged each argument
//     against the UNSUBSTITUTED formal — the still-free `(T) -> int` — so an
//     AGREEING argument was REFUSED, and a lambda's parameter position
//     stayed open.
//
// THE FIX. The imported channel's unifier REACHES a declaration-less
// constructed head (the same-head test the shared §14.5 *Agreement* check
// already uses), and the imported channel's per-argument §5.1 check runs
// against the SUBSTITUTED signature, as the local channel's does.
//
// THE ROWS. All six are RED on the base (the `src/` files reverted to the
// base, the test binary rebuilt, `--no-results-cache`):
//   * rows 1, 2 and 3 are ADMITTED by the fix and REFUSED on the base (the
//     §5.1 report);
//   * row 4 is REFUSED by the fix with the ONE-MODULE diagnostic and is
//     refused on the base with a DIFFERENT one (the §5.1 report is ABSENT);
//   * row 5 is REFUSED by the fix and ADMITTED on the base (it ran);
//   * row 6 is ADMITTED by the fix and REFUSED on the base.
//
// The one-module twins of the rows are NOT gtest rows (lane contract §7: a
// row that is green on the base pins nothing): they travel as
// conformance-corpus candidates in
// /var/tmp/bezel-scratch/r47-m116-10807/probes/corpus-candidates/.
//
// A NOTE ON THE LEAK ORACLE. Rows 1 and 6 pass a COLLECTION to a generic
// method, and such a call does NOT discharge that collection's disposal
// obligation (MEASURED, PRE-EXISTING, and not this fix's — the LOCAL channel
// leaks the same array the same way: the one-module twin of row 1 leaks
// exactly "184 byte(s) leaked in 2 allocation(s)" under LSan). Those two rows
// therefore assert the VERDICT, the stdout and the exit code, and NOT the
// absence of a leak — a leak assertion there would pin that pre-existing
// defect instead of this one. Rows 2 and 3 carry the REAL leak oracle:
// row 2's callee takes no collection (so the row allocates nothing), and
// row 3's argument is a FUNC-typed VARIABLE (MEASURED: no leak).

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAotModules — AOT harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

// The imported library.
//   `Q10807.F` is the ISSUE's shape: `xs: Array<T>` binds `T` from the
//     element type (phase 1) and the function-typed formal is `(T) -> int`.
//   `Q10807.H` is the SAME function-typed formal with a BARE `T` first
//     argument — the collection-free twin, so that a row's leak oracle is
//     real (a generic method that takes a collection parameter does not
//     discharge that collection's disposal obligation).
//   `Q10807.IdentInt` is the METHOD-GROUP (§27.6) argument: a reference
//     formed against the formal's target, `(int) -> int`.
const char* kLib =
    "module L10807; "
    "public static class Q10807 "
    "  public static method F<T>(xs: Array<T>, f: (T) -> int): int "
    "    return 2; "
    "  end F; "
    "  public static method H<T>(x: T, f: (T) -> int): int "
    "    return 2; "
    "  end H; "
    "  public static method IdentInt(i: int): int "
    "    return i; "
    "  end IdentInt; "
    "end Q10807;";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10807; "
        "import System; "
        "import L10807; "
        "public class Program10807 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10807;";
    return runAotModules({ModuleSource{"L10807", kLib},
                          ModuleSource{"M10807", mainSrc}},
                         "M10807");
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10807(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The §5.1 refusal, in the house's own words: the LAMBDA BODY's returned
// value is not convertible to the target type. This is the report the
// ONE-MODULE twin draws for the same program, and the one the imported
// channel must draw now.
void refusedByConversion(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the lambda body's returned value has a type that is not implicitly "
           "convertible to the target type (\xc2\xa7""5.1)"));
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash10807(const JitResult& r, int exitCode,
                      const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10807(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10807(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10807(r);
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

// ROW 1 — the issue's literal repro: an AGREEING method group (§27.6) at the
// IMPORTED generic's function-typed formal. The `xs` argument binds `T` to
// `int`, so the SUBSTITUTED formal is `(int) -> int` and the reference
// converts to it. The ONE-module twin compiles and prints `2`.
// Base: REFUSED — "the call to `F`: argument 2 has a type that is not
// implicitly convertible to the target type (§5.1)".
BEZEL_TEST(module_imported_generic_function_typed_formal_10807,
           an_agreeing_method_group_at_an_imported_generics_function_typed_formal_is_admitted_5_1) {
    JitResult r = runMain(
        "    var xs: Array<int> := [1]; "
        "    Console.WriteLine(Q10807.F(xs, Q10807.IdentInt)); ");
    didNotCrash10807(r, 0, "2\n");
}

// ROW 2 — the same function-typed formal and the same agreeing method group
// at the COLLECTION-FREE twin (`Q10807.H<T>(x: T, f: (T) -> int)`), 200
// calls: the program allocates no collection, so LeakSanitizer's count is 0
// — a REAL oracle.
// Base: REFUSED — the same §5.1 report as row 1.
BEZEL_TEST(module_imported_generic_function_typed_formal_10807,
           an_agreeing_method_group_at_the_collection_free_twin_is_admitted_without_a_leak_9_7) {
    JitResult r = runMain(
        "    var k: int := 1; "
        "    for var i in 0..<200 do "
        "      Console.WriteLine(Q10807.H(k, Q10807.IdentInt)); "
        "    end for; ");
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "2\n";
    didNotCrash10807(r, 0, expected);
    assertNoLeak10807(r);
}

// ROW 3 — the same shape with a FUNC-TYPED VARIABLE (`var fn: (int) -> int`)
// rather than a method reference: the agreeing value at the same formal. The
// ONE-module twin compiles and prints `2`. This row's program leaks nothing
// (MEASURED under LSan), so its leak oracle is real too.
// Base: REFUSED — the same §5.1 report.
BEZEL_TEST(module_imported_generic_function_typed_formal_10807,
           an_agreeing_func_typed_variable_at_an_imported_generics_function_typed_formal_is_admitted_5_1) {
    JitResult r = runMain(
        "    var xs: Array<int> := [1]; "
        "    var fn: (int) -> int := Q10807.IdentInt; "
        "    Console.WriteLine(Q10807.F(xs, fn)); ");
    didNotCrash10807(r, 0, "2\n");
    assertNoLeak10807(r);
}

// ROW 4 — a LAMBDA whose body does NOT convert at the imported formal
// (`lambda(x) => "s"` at `(T) -> int`): the lambda's parameter position is
// closed by the phase-1 binding, and the body's `string` does not convert to
// the formal's `int` return slot (§5.1) — the ONE-module diagnostic.
// Base: REFUSED, but with a DIFFERENT report ("the parameter `x` of this
// lambda cannot be typed: the callee's type parameter `T` is still free at
// this argument's turn") — the §5.1 report is ABSENT.
BEZEL_TEST(module_imported_generic_function_typed_formal_10807,
           a_lambda_whose_body_does_not_convert_at_an_imported_generics_function_typed_formal_is_refused_5_1) {
    JitResult r = runMain(
        "    var xs: Array<int> := [1]; "
        "    Console.WriteLine(Q10807.F(xs, lambda(x) => \"s\")); ");
    refusedByConversion(r);
}

// ROW 5 — the same non-converting lambda with an ANNOTATED parameter
// (`lambda(x: int) => "s"`): the annotation closes the parameter position by
// itself (§14.5 phase 1 — "a lambda's annotated parameter types" are self-
// determined), so the body is typed against the formal's `int` return slot
// and refused with the §5.1 report — the ONE-module diagnostic.
// Base: ADMITTED and RUN (it printed `2`) — the defect the issue names.
BEZEL_TEST(module_imported_generic_function_typed_formal_10807,
           an_annotated_lambda_whose_body_does_not_convert_at_an_imported_generics_function_typed_formal_is_refused_5_1) {
    JitResult r = runMain(
        "    var xs: Array<int> := [1]; "
        "    Console.WriteLine(Q10807.F(xs, lambda(x: int) => \"s\")); ");
    refusedByConversion(r);
}

// ROW 6 — the ADMITTING shape for the lambda: a lambda whose body DOES
// convert (`lambda(x) => 1` at `(T) -> int`). The ONE-module twin compiles
// and prints `2`; across the module boundary the call must be admitted too —
// the lambda's parameter position is closed by the same phase-1 binding.
// Base: REFUSED — "the parameter `x` of this lambda cannot be typed: the
// callee's type parameter `T` is still free at this argument's turn".
BEZEL_TEST(module_imported_generic_function_typed_formal_10807,
           a_lambda_whose_body_converts_at_an_imported_generics_function_typed_formal_is_admitted_5_1) {
    JitResult r = runMain(
        "    var xs: Array<int> := [1]; "
        "    Console.WriteLine(Q10807.F(xs, lambda(x) => 1)); ");
    didNotCrash10807(r, 0, "2\n");
}
