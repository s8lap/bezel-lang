// Sema — §22.5 / §14.5 phase 3 / §15.4 / #10240: a collection-literal
// argument that a REORDERED named argument binds to a T-mentioning formal is
// judged against THAT formal — so the §14.5 phase-3 inference failure fires
// on the reordered spelling of a call the in-order spelling rejects.
//
// THE RULE.
//
// §22.5 (v0.361), *Optional parameters and named arguments*: "Named
// arguments may appear in any order after positional arguments. Each
// supplied argument binds exactly one parameter and each parameter is bound by
// at most one supplied argument."
//
// §14.5 (v0.361), *Inputs and phases*: "Inference runs after arity filtering
// and named-argument binding (§22.5) fix the argument-to-parameter
// correspondence; omitted optional parameters contribute nothing." Phase 1:
// "neither is a collection literal argument, which has no standalone type
// (§15.4), and like `null` it contributes no binding" — so in
// `Take2(xs := [], b := true)` nothing binds `T` at all.
//
// §14.5 (v0.361) phase 3: "A type parameter that remains unbound — it appears
// in no self-determined argument position and no target context supplies it —
// is a compile error naming the parameter."
//
// §15.4 (v0.361), *Collection literals*: "A collection literal has no
// standalone type. It is well-typed only in a context that provides the
// target type: a type annotation, or the parameter type of a method call."
//
// THE DEFECT (#10240, MEASURED on the base r30-c1 @ 10c393227).
// `ExprTC::typeCall`'s §14.5 phase-3 collection-literal check — the block
// #4895's rework-redo added, the one whose comment reads "the rework-redo's
// classifier also needs to inspect subsequent parameter positions for
// heterogeneous literals" — walked the call's arguments and the callee's
// formals TOGETHER BY INDEX: `ce.args[pi].value` against `md->params[pi]`.
//
// MEASURED on the base:
//
//   `G.Take2(b := true, xs := [1, "s"])`   rejected (phase 3)
//   `G.Take2(xs := [1, "s"], b := true)`   ACCEPTED   ← the defect
//   `G.Take2(b := true, xs := [])`         rejected (phase 3)
//   `G.Take2(xs := [], b := true)`         ACCEPTED   ← the defect
//
// The first and the second are the SAME call (§22.5 binds `xs := [1, "s"]` to
// the formal `xs` either way), so the two spellings must get the same verdict.
// In the reordered spelling the loop paired the literal with the formal
// `b: bool` — a type that mentions no type parameter — and skipped it, so the
// literal was never inspected at the T-mentioning position and the phase-3
// inference failure was never reported.
//
// The accepted spelling is not merely unchecked: the base compiled it and
// printed "2" (the literal's count) — a heterogeneous literal silently built
// against a type parameter the compiler never determined.
//
// This is the THIRD loop of `typeCall` that paired arguments with formals by
// written index: #10048 (the §15.4 element check) and #10049 (the bare-null
// lambda check) are the first two, and both are fixed on the base.
//
// THE FIX. The loop iterates the §22.5 CORRESPONDENCE — the argument bound to
// each PARAMETER — and not the argument's written position: the same binder
// (`bindArgsToParams`) and the same `callBinding` map #9328, #10048, #10049,
// #10060 and #10061 already read.
//
// ⚠ Every row is RED on the base. The in-order named spelling, the
// all-positional spelling and the correctly-typed reordered spelling are
// green on the base and travel as conformance-corpus candidates (lane
// contract §7), not as rows.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The callee: the issue's own two-formal generic method (`b` FIRST, `xs`
// second) and the mirrored sibling (`xs` first, `b` second) — so the escape
// can be shown in BOTH directions, and the literal's written index and the
// formal's index differ in each.
const char* kCallee =
    "module M; "
    "import System; "
    "public class G "
    "  public static method Take2<T>(b: bool, xs: Array<T>): int "
    "    return xs.Count; "
    "  end Take2; "
    "  public static method Take<T>(xs: Array<T>, b: bool): int "
    "    return xs.Count; "
    "  end Take; "
    "end G; "
    "public class Program ";

std::string program(const std::string& mainBody) {
    return std::string(kCallee) +
           "  public static method Main(): int " + mainBody +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the ASan leg embeds in the diagnostic text when it fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The §14.5 phase-3 collection-literal diagnostic, naming the type parameter
// that stayed unbound.
bool hasPhase3LiteralDiag(const JitResult& r, const std::string& callee) {
    const std::string infer =
        "cannot infer the type argument `T` of `" + callee + "`'s call";
    return diagnosticMessageContains(r, infer.c_str()) &&
           diagnosticMessageContains(r, "phase 3 of §14.5") &&
           diagnosticMessageContains(
               r,
               "a collection literal at a T-mentioning argument position");
}

}  // namespace

// ROW 1 — the issue's own repro: the literal is written FIRST but binds the
// SECOND formal. Base: ACCEPTED, and the program printed "2" — a
// heterogeneous literal built against a type parameter the compiler never
// determined. Fixed: the §14.5 phase-3 rejection naming `T`.
BEZEL_TEST(sema_named_arg_reordered_collection_literal_inference_10240,
           issue_repro_heterogeneous_literal_written_first_binds_the_second) {
    auto r = runAot(program(
        "    var n: int := G.Take2(xs := [1, \"s\"], b := true); "
        "    Console.WriteLine(n.ToString()); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasPhase3LiteralDiag(r, "Take2"));
    // The program never reached codegen, so the sanitizer never saw a run.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ROW 2 — the EMPTY literal, reordered: nothing binds `T` at all (a
// collection literal contributes no binding, §14.5 phase 1), so phase 3 must
// name it. This is the shape the rule corpus already pins in its IN-ORDER
// spelling (`tests/conformance/rules/cases/s14_5_4808.bzl`). Base: ACCEPTED,
// and the program printed "0". Fixed: the same §14.5 phase-3 rejection.
BEZEL_TEST(sema_named_arg_reordered_collection_literal_inference_10240,
           issue_repro_empty_literal_written_first_binds_the_second) {
    auto r = runAot(program(
        "    var n: int := G.Take2(xs := [], b := true); "
        "    Console.WriteLine(n.ToString()); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasPhase3LiteralDiag(r, "Take2"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ROW 3 — the MIRRORED permutation: the callee's formal order is `xs` FIRST
// and `b` second, and the literal is written LAST, so the literal's written
// index (1) names the formal `b: bool` — the escape in the other direction.
// Base: ACCEPTED (the loop paired the literal with `b`, a formal that
// mentions no type parameter, and paired the argument `true` with
// `xs: Array<T>`, which it read as a binding argument). Fixed: the same
// §14.5 phase-3 rejection naming `T`.
BEZEL_TEST(sema_named_arg_reordered_collection_literal_inference_10240,
           mirrored_permutation_literal_written_last_binds_the_first) {
    auto r = runAot(program(
        "    var n: int := G.Take(b := true, xs := [1, \"s\"]); "
        "    Console.WriteLine(n.ToString()); "));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(hasPhase3LiteralDiag(r, "Take"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}
