// Sema — #10806 (§22.6 *Lambda-literal arguments* / stage 3 "Applicability
// over the (substituted) signatures", §5.1, §14.5 *Interaction with
// overloading*, v0.363): an overload set whose GENERIC candidate's inference
// FAILS, called with a LAMBDA at the SIBLING's `int` parameter, compiled in
// ONE module and handed the CLOSURE'S BITS to the callee as the sibling's
// `int`.
//
// THE SHAPE (the issue's literal repro). The overload set
//
//     public static method Ov<T>(xs: Array<T>, f: (T) -> T): int
//     public static method Ov<T>(xs: Array<T>, n: int): int
//
// called `Ov(xs, lambda(x) => "s")` with `xs: Array<int>`.
//
// §14.5 (v0.363) *Interaction with overloading*: "Inference is per candidate
// and precedes applicability: each generic candidate infers against the call
// independently; a candidate whose inference fails is inapplicable and drops
// out (the call then resolves among the remaining candidates as usual)."
// The first candidate's inference FAILS: `xs: Array<int>` binds `T` to `int`
// (phase 1) and the lambda's inferred return type `string` binds `T` to
// `string` (phase 2) — two different bindings for one type parameter.
//
// §22.6 (v0.363) *Lambda-literal arguments*: "A lambda literal has no static
// type of its own; applicability and ranking at that argument position are
// decided by its inferred return type." §5.1 admits NO conversion from a
// function type to a PRIMITIVE target, so the sibling — whose parameter is
// `int` — is INAPPLICABLE at the lambda argument (§22.6 stage 3 reads the
// SUBSTITUTED signatures), and no candidate applies: the call is an ERROR
// (§22.6 stage 7).
//
// THE DEFECT (MEASURED on the base `r30-c1` @ 6714958fc).
// `resolveOverload`'s grid left a lambda-literal argument's cell at its
// `Exact` default when the candidate's parameter was not function-typed
// (`gradeLambdaLiteralCell` answers `Unknown` for such a slot, and §10604's
// `neutralLambdaCols` makes that `Unknown` a tie), and the undecidable arm's
// ladder DECLINED the same pair (the grid's `judgeable` does not admit a
// function type). So the candidate that cannot receive the argument SURVIVED;
// the local multi-overload path skips the per-argument §5.1 check for a
// GENERIC chosen overload (`checkCallArity`'s multi-overload arm), and the
// closure's BITS reached the callee as the sibling's `int`.
//
// MEASURED, one module, on the base:
//
//   * the sibling declared FIRST: the program COMPILED and RAN — the sibling
//     ran with the garbage int (printed `22`);
//   * the generic candidate declared FIRST: the program was REFUSED with the
//     §14.1 agreement report (a later commit, the R47 #10604 per-candidate
//     lambda grading, made the local path refuse that order).
//
// §22.6's pipeline contains NO declaration-order rule, so the two orders must
// agree: the call is an ERROR in both.
//
// THE FIX (`src/sema/ExprTypecheck_Calls.cpp`): a lambda-literal argument at
// a parameter that cannot receive a CLOSURE (a PRIMITIVE slot — §5.1's
// reference conversion reaches `Object` and nothing else) is judged
// INAPPLICABLE where §22.6 stage 3 decides it: in `resolveOverload`'s grid
// and in the undecidable arm's ladder (which serves the case where the grid
// judged NOTHING).
//
// THE ROWS.
//   * rows 1 and 2 are RED on the base (the `src/` file reverted, the test
//     binary rebuilt, `--no-results-cache`): the program COMPILED and ran —
//     the sibling with the garbage int — so the refusal the row asserts is
//     ABSENT;
//   * row 3 is the ADMITTING TWIN — the same shape with the sibling's
//     parameter FUNCTION-typed, so the lambda DOES reach it. It is the
//     suite's boundary control (a corpus case cannot express the 200-round
//     leak oracle): GREEN on the base by design, and RED under the plausible
//     wrong fix this commit body names — one that refuses every overload
//     call that carries a lambda-literal argument.
//
// The one-module twin of the ISSUE's literal order (the generic candidate
// declared first) is REFUSED on the base and on the fix, so it is not a gtest
// row (lane contract §7: a row that is green on the base pins nothing): it
// travels as a conformance-corpus candidate with this lane's probe directory.

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot — AOT test harness
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10806(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The call is REFUSED: the program did not run, the compiler reported an
// error at a real source location, and the report names the type parameter
// and the two bindings (§14.5 *Agreement* — "Two different bindings are an
// inference failure: a compile error naming the type parameter and both
// types").
void refused10806(const JitResult& r, const std::string& paramName) {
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
void didNotCrash10806(const JitResult& r, int exitCode,
                      const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10806(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10806(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10806(r);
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

// ROW 1 — the issue's shape, the SIBLING declared FIRST: the order that
// admitted the call on the base and handed the closure's bits to the
// sibling's `int`.
//
// The callee's first parameter is `xs: Array<T>` — a BUILT-IN GENERIC
// instantiation, which the grid's `judgeable` does not admit, so the grid
// judged NOTHING and the undecidable arm's ladder decided.
//
// Base: compiles and prints `22` — the sibling, with the garbage int.
BEZEL_TEST(overload_lambda_at_primitive_parameter_10806,
           a_lambda_at_a_primitive_parameter_of_an_overload_set_is_refused_22_6) {
    JitResult r = runAot(
        "module M10806; "
        "import System; "
        "public static class Q10806 "
        "  public static method Ov<T>(xs: Array<T>, n: int): int "
        "    return 22; "
        "  end Ov; "
        "  public static method Ov<T>(xs: Array<T>, f: (T) -> T): int "
        "    return 11; "
        "  end Ov; "
        "end Q10806; "
        "public class Program10806 "
        "  public static method Main(): int "
        "    var xs: Array<int> := [1]; "
        "    Console.WriteLine(Q10806.Ov(xs, lambda(x) => \"s\")); "
        "    return 0; "
        "  end Main; "
        "end Program10806;");
    refused10806(r, "T");
}

// ROW 2 — the same shape with a JUDGEABLE first column (`x: T` against the
// literal `5`), so the grid decides (the lambda column's cell) rather than
// the undecidable arm's ladder. The two paths are separate, and the fix
// judges the pair in both.
//
// Base: compiles and prints `22` — the sibling, with the garbage int.
BEZEL_TEST(overload_lambda_at_primitive_parameter_10806,
           a_lambda_at_a_primitive_parameter_of_a_decidable_overload_set_is_refused_22_6) {
    JitResult r = runAot(
        "module M10806b; "
        "import System; "
        "public static class Q10806b "
        "  public static method Ov<T>(x: T, n: int): int "
        "    return 22; "
        "  end Ov; "
        "  public static method Ov<T>(x: T, f: (T) -> T): int "
        "    return 11; "
        "  end Ov; "
        "end Q10806b; "
        "public class Program10806b "
        "  public static method Main(): int "
        "    Console.WriteLine(Q10806b.Ov(5, lambda(x) => \"s\")); "
        "    return 0; "
        "  end Main; "
        "end Program10806b;");
    refused10806(r, "T");
}

// ROW 3 — the ADMITTING TWIN (the suite's boundary control). The same
// overload set, but the sibling's parameter is FUNCTION-typed, so the lambda
// DOES reach it: the failing generic candidate drops out (§14.5 *Interaction
// with overloading*) and the sibling is selected — the call must still
// compile and run.
//
// The first argument is a BARE `T` (not a collection): a generic method that
// takes a collection parameter does NOT discharge that collection's disposal
// obligation (MEASURED, pre-existing, and not this fix's), so an array would
// make the row pin that pre-existing leak instead of the resolution rule.
//
// GREEN on the base by design; RED under the wrong fix this commit body
// names — one that refuses every overload call carrying a lambda-literal
// argument.
BEZEL_TEST(overload_lambda_at_primitive_parameter_10806,
           a_lambda_at_a_function_typed_parameter_of_an_overload_set_still_runs_22_6) {
    JitResult r = runAot(
        "module M10806c; "
        "import System; "
        "public static class Q10806c "
        "  public static method Ov<T>(x: T, g: (T) -> string): int "
        "    return 22; "
        "  end Ov; "
        "  public static method Ov<T>(x: T, f: (T) -> T): int "
        "    return 11; "
        "  end Ov; "
        "end Q10806c; "
        "public class Program10806c "
        "  public static method Main(): int "
        "    var k: int := 1; "
        "    for var i in 0..<200 do "
        "      Console.WriteLine(Q10806c.Ov(k, lambda(x) => \"s\")); "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end Program10806c;");
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "22\n";
    didNotCrash10806(r, 0, expected);
    assertNoLeak10806(r);
}
