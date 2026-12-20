// §22.6 *Generic candidates* / §14.5 *Interaction with overloading* (v0.363) —
// #10842: an overload set with a GENERIC candidate whose FIRST lambda-literal
// argument does not type under its OWN row: the failed candidate's error is
// reported and the call is REFUSED (in one declaration order), instead of the
// candidate dropping out and the call resolving among the remaining candidates.
//
// THE RULES.
//   §22.6 (v0.363) *Generic candidates*: "inference runs independently for each
//   generic candidate, and a candidate whose inference fails is inapplicable —
//   the call resolves among the remaining candidates WITHOUT ERROR FROM THE
//   FAILED ONE."
//   §22.6 (v0.363) *Resolution pipeline (road-map)*: the stages are "2.
//   Per-candidate type-argument inference for generic candidates — §14.5. 3.
//   Applicability over the (substituted) signatures … 4. Exact-match ranking
//   over the applicable candidates … 5. The defaulted-arity tie-break … 6.
//   The non-generic preference … 7. Failing a unique winner: the ambiguity
//   error". The pipeline is a function of the candidates' SUBSTITUTED SIGNATURES
//   and the ARGUMENTS; it contains no declaration-order rule anywhere.
//   §14.5 (v0.363) *Interaction with overloading*: "Inference is per candidate
//   and precedes applicability: each generic candidate infers against the call
//   independently; a candidate whose inference fails is inapplicable and drops
//   out (the call then resolves among the remaining candidates as usual)."
//   §22.6 (v0.363) *Lambda-literal arguments*: "The lambda's parameters take
//   the candidate's (substituted) parameter types (§27.4) and the body is typed
//   (§27.3)".
//
// THE DEFECT.  The call-argument visitor — the pass that types the call's
// lambda-literal arguments, which runs BEFORE the §22.6 resolution — types the
// lambda against ONE member of the overload set (the FIRST same-name member),
// and §14.5's phase-2 closing sentence ("If a lambda's parameter positions are
// still open after this phase, inference fails: annotate the lambda's
// parameters or supply explicit type arguments") is reported THERE.  The
// #10604 fix-forward made the §22.6 resolution judge the lambda column PER
// CANDIDATE (so the candidate whose own row the body does not type under drops
// out, silently, §14.5), and it rolled back the diagnostics the pre-resolution
// visit produced for the LOSING candidate's row — but the phase-2 report is
// produced while the pre-resolution visit computes the lambda's EXPECTED TYPE,
// BEFORE that rollback's mark, so it ESCAPED the rollback.
//
// MEASURED on the base (`r30-c1`): with the GENERIC candidate declared FIRST,
// the program is REFUSED —
//   "the parameter `r` of this lambda cannot be typed: the callee's type
//    parameter `R` is still free at this argument's turn, and §14.5 phase 2
//    types the call's lambda-literal arguments in argument order …" (§14.5)
// — while the SAME overload set with the CLOSED candidate declared FIRST
// compiles and prints `closed:31`.  The answer depended on the DECLARATION
// ORDER, which §22.6's pipeline does not allow.
//
// THE ROWS.  Row 1 calls the SAME call in BOTH declaration orders and requires
// the SAME answer, so a resolution that answered in declaration order passes
// one order and fails the other — the PAIR is the test.  Row 2 runs the same
// call 200 times (a closure per iteration) and checks that nothing leaks.
//
// EVERY row is RED on the base (`r30-c1`): the generic-first order is REFUSED
// (the false diagnostic above), so the row fails on `r.ran`.

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The GENERIC candidate of #10842's repro: its FIRST lambda-literal argument
// sits at a `(string) -> R` slot, so the lambda's parameter takes the type
// the candidate's OWN row gives it (§27.4) — a `string` — and the body
// `v * 10` does not type under that row.  The candidate's inference therefore
// fails and the candidate drops out (§14.5 / §22.6).
const char* kGeneric =
    "  public static method Fwd<T, R>(f: (string) -> R, g: (R) -> string, "
    "x: T): string\n"
    "    return \"open:\" + g(f(\"z\"));\n"
    "  end Fwd;\n";

// The CLOSED candidate: exact at every position, so it wins once the generic
// one has dropped out (§22.6's ranking over the remaining candidates).
const char* kClosed =
    "  public static method Fwd(f: (int) -> int, g: (int) -> string, "
    "x: int): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n";

// The call: the first lambda-literal argument's body does not type under the
// generic candidate's own row; the second lambda's parameter is the generic
// candidate's own `R`, which that failed row never binds.
const char* kCall =
    "G.Fwd(lambda(v) => v * 10, lambda(r) => (r + 1).ToString(), 3)";

// The two DECLARATION ORDERS of the same overload set, and the same call.
std::string program(const std::string& decls, const std::string& call) {
    return std::string("module M;\nimport System;\npublic class G\n") + decls +
           "end G;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    Console.WriteLine(" + call + ");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string genericFirst() {
    return program(std::string(kGeneric) + kClosed, kCall);
}

std::string closedFirst() {
    return program(std::string(kClosed) + kGeneric, kCall);
}

// The row: the program compiled, it ran, it exited with the program's own
// exit code, and it printed exactly what the spec's answer is.
void expectClosed31(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "closed:31\n");
}

// The diagnostic text of a result, for the leak census.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

}  // namespace

// §22.6 *Generic candidates* (v0.363) — the generic candidate's inference
// fails at its FIRST lambda-literal argument, so it drops out SILENTLY and the
// closed candidate wins — in BOTH declaration orders (`closed:31`).
BEZEL_TEST(sema_overload_generic_candidate_drops_out_10842,
           the_generic_candidate_whose_first_lambda_fails_under_its_own_row_drops_out_in_both_declaration_orders_22_6) {
    expectClosed31(runAot(genericFirst()));
    expectClosed31(runAot(closedFirst()));
}

// The same call, 200 times: a closure per iteration, so a leak in the
// dropped-candidate path shows up.  LeakSanitizer prints a SUMMARY line only
// when it finds a leak, so "no summary" is 0 leaked allocations / 0 bytes.
BEZEL_TEST(sema_overload_generic_candidate_drops_out_10842,
           the_dropped_generic_candidate_leaks_nothing_over_two_hundred_iterations_22_6) {
    std::string src =
        "module M;\nimport System;\npublic class G\n";
    src += kGeneric;
    src += kClosed;
    src +=
        "end G;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var n := 0;\n"
        "    while n < 200 do\n"
        "      Console.WriteLine(" +
        std::string(kCall) +
        ");\n"
        "      n := n + 1;\n"
        "    end while;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "closed:31\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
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
