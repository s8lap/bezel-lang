// Sema — #8682 / §14.5 *Interaction with overloading* + phase 1 + phase 3,
// §22.6 (v0.361).
//
// THE DEFECT. §14.5 (v0.361), *Interaction with overloading*: "Inference is
// per candidate and precedes applicability: each generic candidate infers
// against the call independently; a candidate whose inference fails is
// inapplicable and drops out (the call then resolves among the remaining
// candidates as usual)." §14.5 phase 1: "a bare `null` literal argument is
// not self-determined and contributes no binding"; phase 2 binds "the lambda's
// inferred return type", which a body that is a bare `null` does not have.
//
//     public static method F<T, K>(xs: Array<T>, key: (T) -> K): int   // 1
//     public static method F<T>(xs: Array<T>, key: (T) -> string?): int // 2
//     ...
//     Console.WriteLine(Q.F(xs, lambda(v) => null));
//
// The `F<T, K>` candidate's inference FAILS — the bare-`null` body binds
// nothing, so `K` stays unbound — so that candidate is inapplicable and drops
// out, and `F<T>` (whose `T` the `xs` argument binds) is applicable and wins.
// The program is legal and must print `2`.
//
// MEASURED on the base (r30-c1 @ 40fef5b5a): REJECTED — "cannot infer the
// type argument `K` of `F`'s call — a lambda argument whose body is a bare
// `null` contributes no binding (§14.5 phase 1: ...)". The candidate whose
// inference failed was KEPT in the candidate set, and the §14.5 phase-3 check
// then reported the failure on the selection it had already made.
//
// THE FIX is in `resolveMethodOverload` (src/sema/ExprTypecheck_Calls.cpp):
// the candidate-selection inference reads a bare-`null` lambda body the way
// `typeCall`'s own inference reads it (the body contributes no return
// binding), and a candidate whose inference leaves a type parameter unbound
// — with the CERTAIN evidence that only a bare-`null` lambda body was to
// bind it — is inapplicable and drops out of the candidate set.
//
// THE VALUES. Every accepted row asserts the program's EXACT stdout, so a
// candidate that was admitted but not lowered (a degraded slot) fails the
// row, and the accepted rows run the call 200 times so the sanitizer leg has
// a leak signal.
//
// ORACLE. `runAot`. Each row asserts EXACT stdout, the exit code, and no
// leak; a row that only checked "it compiled" could not tell the surviving
// candidate from the dropped one.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The `Box` class the repro's argument needs.
const char* kBox =
    "public class Box "
    "  public Name: string; "
    "  public Age: int; "
    "  public constructor(n: string, a: int) Name := n; Age := a; end constructor; "
    "end Box; ";

// The two overloads of the issue's repro, in the issue's declaration order:
// the candidate whose inference fails FIRST, the applicable one second.
const char* kOverloadsGenericFirst =
    "public static class Q "
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K): int "
    "    return 1; "
    "  end F; "
    "  public static method F<T>(xs: Array<T>, key: (T) -> string?): int "
    "    return 2; "
    "  end F; "
    "end Q; ";

// The program: the overload set plus a `Main` that calls it `loops` times
// and prints the LAST result. `loops` of 1 keeps the cheap rows cheap; the
// leak row uses 200.
std::string program(const std::string& overloads, const std::string& lambdaArg,
                    int loops) {
    return std::string("module M8682; ") + kBox + overloads +
           "public class Program "
           "  public static method Main() "
           "    var xs: Array<Box> := [new Box(\"ann\", 30), new Box(\"dan\", 35), "
           "new Box(\"bob\", 25), new Box(\"cho\", 40)]; "
           "    var last: int := 0; "
           "    for var i in 0..<" + std::to_string(loops) + " do "
           "      last := Q.F(xs, " + lambdaArg + "); "
           "    end for; "
           "    Console.WriteLine(last); "
           "  end Main; "
           "end Program;";
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// §14.5 "Interaction with overloading": the `F<T, K>` candidate's inference
// fails (the bare-`null` body binds nothing), so it drops out, and `F<T>` —
// whose `T` the `xs` argument binds — is applicable and wins.
//
// MEASURED pre-fix (r30-c1): REJECTED — "cannot infer the type argument `K`
// of `F`'s call — a lambda argument whose body is a bare `null` contributes
// no binding (§14.5 phase 1: ...)".
BEZEL_TEST(overload_candidate_inference_dropout_8682,
           failing_generic_candidate_drops_out_spec_14_5_22_6) {
    JitResult r = runAot(program(kOverloadsGenericFirst,
                                  "lambda(v) => null", 200));
    didNotCrash(r, 0, "2\n");
    assertNoLeak(r);
}

// The ANNOTATED spelling of the same shape: the lambda's parameter type is
// self-determined (§14.5 phase 1's last bullet), so `T` is bound from the
// lambda's own parameter slot as well as from `xs` — but its RETURN is still
// a bare `null`, so `K` is still unbound and the `F<T, K>` candidate still
// fails its inference and still drops out.
//
// MEASURED pre-fix (r30-c1): REJECTED — the same "cannot infer the type
// argument `K`" diagnostic.
BEZEL_TEST(overload_candidate_inference_dropout_8682,
           annotated_lambda_body_drops_the_same_candidate_spec_14_5_22_6) {
    JitResult r = runAot(program(kOverloadsGenericFirst,
                                  "lambda(v: Box) => null", 1));
    didNotCrash(r, 0, "2\n");
    assertNoLeak(r);
}
