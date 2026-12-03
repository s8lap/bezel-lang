// Sema — §22.5 / §14.5 phase 3 / #10049: a bare-null-lambda argument that a
// REORDERED named argument binds to a formal is judged against that formal —
// so the type parameter its return slot was to bind stays UNBOUND and §14.5
// phase 3 rejects the call, exactly as the in-order spelling does.
//
// THE RULE.
//
// §22.5 (v0.361), *Optional parameters and named arguments*: "Named
// arguments may appear in any order after positional arguments. Each
// supplied argument binds exactly one parameter and each parameter is bound
// by at most one supplied argument."
//
// §14.5 (v0.361), *Inputs and phases*: "Inference runs after arity filtering
// and named-argument binding (§22.5) fix the argument-to-parameter
// correspondence; omitted optional parameters contribute nothing." Phase 1:
// "a bare `null` literal argument is not self-determined and contributes no
// binding" — a lambda whose body is a bare `null` has no self-determined
// return type, so phase 2 binds nothing from it either. Phase 3: "A type
// parameter that remains unbound — it appears in no self-determined argument
// position and no target context supplies it — is a compile error naming the
// parameter".
//
// THE DEFECT (#10049, MEASURED on the base r30-c1 @ ee9612b91).
// `ExprTC::typeCall`'s bare-null-lambda loop (the block #8626's fix-forward
// added, src/sema/ExprTypecheck_Calls.cpp) walked the call's arguments and
// the callee's formals TOGETHER BY INDEX — `ce.args[pi].value` against
// `md->params[pi]` — so it looked for the bare-null lambda at the formal
// the lambda's WRITTEN index names, not at the formal §22.5 binds it to.
//
// MEASURED on the base:
//
//   `G.F(key := lambda(v) => null, xs := [1])`   ACCEPTED
//   `G.F(xs := [1], key := lambda(v) => null)`   rejected (phase 3)
//
// The first is the SAME call as the second (§22.5 binds `key := lambda(v)
// => null` to the formal `key` either way), so the two spellings must get
// the same verdict. In the reordered spelling the loop paired the lambda
// with the formal `xs: Array<T>` (not a function type, so it was skipped)
// and the formal `key: (T) -> K` with the argument `[1]` (not a lambda, so
// it was skipped) — `K` was never seen to be unbound, so no diagnostic was
// raised at all.
//
// THE FIX. The loop iterates the §22.5 CORRESPONDENCE — the argument bound
// to each PARAMETER — and not the argument's written position, the same
// binder (`bindArgsToParams`) and the same `callBinding` map #9328,
// #10060 and #10061 already read.
//
// ⚠ Every row is RED on the base. The in-order named spelling and the
// positional spelling are green on the base and travel as conformance-
// corpus candidates (lane contract §7), not as rows.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The callee: the issue's two-formal generic method, and a three-formal
// sibling whose `first: T` argument binds `T` explicitly, so the
// permutation row's only unbound type parameter is `K` — the one the
// bare-null lambda was to bind.
const char* kCallee =
    "module M; "
    "import System; "
    "public class G "
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K): int "
    "    return 0; "
    "  end F; "
    "  public static method F3<T, K>(xs: Array<T>, key: (T) -> K, "
    "                            first: T): int "
    "    return 0; "
    "  end F3; "
    "end G; "
    "public class Program ";

std::string program(const std::string& mainBody) {
    return std::string(kCallee) +
           "  public static method Main(): int " + mainBody +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The §14.5 phase-3 diagnostic, naming the type parameter that stayed
// unbound.
bool hasCannotInferDiag(const JitResult& r) {
    return diagnosticMessageContains(
               r, "cannot infer the type argument `K` of `F`'s call") &&
           diagnosticMessageContains(r, "bare `null`");
}

}  // namespace

// ROW 1 — the issue's own repro: the lambda is written FIRST but binds the
// SECOND formal. Base: ACCEPTED, with no diagnostic at all. Fixed: the §14.5
// phase-3 rejection naming `K`.
BEZEL_TEST(sema_named_arg_reordered_bare_null_lambda_inference_10049,
           issue_repro_lambda_written_first_binds_the_second_formal) {
    auto r = runAot(program(
        "    Console.WriteLine(G.F(key := lambda(v) => null, xs := [1])"
        ".ToString()); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasCannotInferDiag(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no target context supplies it, so `K` remains unbound"));
}

// ROW 2 — a THREE-argument permutation: the lambda is written FIRST, binds
// the SECOND formal, and the third argument (`first := 1`) binds `T` — so
// `K` is the only unbound type parameter the call carries. Base: ACCEPTED.
// Fixed: the same §14.5 phase-3 rejection naming `K`.
BEZEL_TEST(sema_named_arg_reordered_bare_null_lambda_inference_10049,
           three_argument_permutation_lambda_written_first_binds_the_second) {
    auto r = runAot(program(
        "    Console.WriteLine(G.F3(key := lambda(v) => null, first := 1, "
        "                       xs := [1]).ToString()); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "cannot infer the type argument `K`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "bare `null`"));
}
