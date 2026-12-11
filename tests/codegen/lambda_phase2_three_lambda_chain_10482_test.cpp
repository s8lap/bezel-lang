// Codegen — §14.5 phase 2 / §27.4 / §22.5 / #10482: a THREE-lambda in-order
// §14.5 phase-2 inference chain types EVERY one of its lambdas.
//
// THE RULES.
//
//   * §14.5 (v0.361) phase 2 (*Function-typed arguments, left to right*):
//     "For each lambda-literal argument in argument order: the bindings
//     established so far are substituted into its parameter's function type;
//     if every parameter position of the lambda is then closed, the lambda's
//     parameters take those types … the lambda's inferred return type then
//     unifies against the function type's return position, binding type
//     parameters still free. … A later function-typed argument may use
//     bindings an earlier one produced."
//   * §22.5 (v0.361): the argument-to-parameter correspondence is fixed before
//     inference runs; §27.4 (v0.361): the omitted annotation takes the
//     target's parameter type.
//
// THE DEFECT (#10482, MEASURED on the base `r30-c1` = 9bf8f120a).  The
// phase-2 pass refused the WHOLE chain: at the FIRST lambda's turn it
// demanded that EVERY type parameter of the callee already be bound at that
// turn, and a CHAIN binds its last type parameter only through a LATER
// lambda's return slot:
//
//   Run<T, R, S>(f: (T) -> R, g: (R) -> S, h: (S) -> string, x: T)
//
// `S` is bound by `g`'s return slot (`g`'s inferred return type unified
// against its formal's return position, §14.5 phase 2), so at `f`'s turn `S`
// was bound by nothing — and the whole chain's inference was refused.  Every
// lambda of the call was then left UNTYPED and lowered at the placeholder, so
// the issue's literal repro COMPILED CLEAN and printed an EMPTY line (and
// SEGFAULTed when the result was captured in a local first).  With every
// lambda parameter annotated the same program printed `31`, and the
// two-lambda version of the chain worked — the defect started with the THIRD
// link.
//
// THE FIX.  The completeness guard asks whether EVERY type parameter of the
// callee is one codegen binds AT THIS CALL SITE, and it read three sources:
// an argument's static type, the callee's declared return type, and THIS
// lambda's own return slot.  A type parameter a LATER lambda-literal
// argument binds through its formal's return slot is bound at this call site
// too — codegen's own monomorphization walks EVERY argument of the call and
// unifies each function-typed formal's return slot against that argument's
// own function type (#8527's arm in `applyMethodGenericSubst`,
// LlvmBackend_Calls2.cpp); the argument's ORDER does not matter to it.  The
// guard now reads that fourth source, and the chain types.
//
// The PHASE's order is unchanged: a lambda's own parameter positions must
// still be closed at the lambda's OWN turn (§14.5 phase 2's "if every
// parameter position of the lambda is then closed"), and a binding a LATER
// argument produces still does not reach back into an EARLIER lambda's
// parameter position — the REVERSED chain is still rejected by #10073's
// diagnostic (`tests/sema/lambda_phase2_open_param_10073_test.cpp`), which
// this file does not repeat (that row is green on the base as well).
//
// THE ROWS.  All four are RED on the base (the `src/` file reverted, the test
// binary rebuilt, `--no-results-cache`): every row prints an EMPTY line where
// `31` / `33` are expected.
//
// The base-green controls — the ANNOTATED spelling of the same call, and the
// two-lambda chain — are NOT gtest rows (lane contract §7: a row that is
// green on the base pins nothing).  They travel as conformance-corpus
// candidates:
//   /var/tmp/bezel-scratch/r45-m149-three-lambda-chain/probes/corpus-candidates/
//     lambda_phase2_chain_annotated.bzl
//     lambda_phase2_two_lambda_chain.bzl
//     lambda_phase2_chain_imported_annotated.bzl
//
// WHY EVERY ROW RUNS THE GENERATED CODE UNDER THE SANITIZER.  The defect's
// visible face is a lowered-at-the-placeholder lambda, so the oracle is the
// program's own OUTPUT (and its exit code) — a lambda typed at the
// placeholder reads whatever the slot happens to hold.  `runAotChecked`
// compiles the generated code with AddressSanitizer, so the chain's own ABI
// (three closures, each with its own frame, called through the callee's
// monomorphized signature) is checked by the sanitizer and not merely observed
// through the printed number.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotChecked;
using bezel::test::runAotModulesChecked;

namespace {

// The issue's literal repro (#10482), VERBATIM — the module, the callee and
// the program's shell:
//
//   line  4:  ... Run<T, R, S>(f: (T) -> R, g: (R) -> S, h: (S) -> string, x: T): string
//   line 10:  G.Run(lambda(v) => v * 10, lambda(r) => r + 1, lambda(s) => s.ToString(), 3)
//
// The chain's reading: `T = int` from `x`, then `R = int` from `f`'s return
// (`v * 10`), then `S = int` from `g`'s return (`r + 1`), and the third
// lambda is typed `(int) -> string` — so the program prints `30 + 1` = `31`.
const char* kChainHead =
    "module M10482;\n"
    "import System;\n"
    "public class G10482\n"
    "  public static method Run<T, R, S>(f: (T) -> R, g: (R) -> S, "
    "h: (S) -> string, x: T): string\n"
    "    return h(g(f(x)));\n"
    "  end Run;\n"
    "end G10482;\n"
    "public class Program10482\n"
    "  public static method Main(): int\n";

// The chain's call — the issue's own line.
const char* kChainCall =
    "    Console.WriteLine(G10482.Run(lambda(v) => v * 10, lambda(r) => r + 1, "
    "lambda(s) => s.ToString(), 3));\n";

// The chain's tail — the exit and the closing braces.
const char* kChainTail =
    "    return 0;\n"
    "  end Main;\n"
    "end Program10482;\n";

// The FOUR-lambda chain: one link further along the same shape
// (`h: (S) -> U`, `k: (U) -> string`), so the phase-2 pass types four
// lambdas in source order: `f` gives `R = int` (`v * 10` = 30), `g` gives
// `S = int` (`r + 1` = 31), `h` gives `U = int` (`s + 2` = 33), and `k` is
// typed `(int) -> string`.
const char* kChain4Head =
    "module M10482;\n"
    "import System;\n"
    "public class G10482\n"
    "  public static method Run<T, R, S, U>(f: (T) -> R, g: (R) -> S, "
    "h: (S) -> U, k: (U) -> string, x: T): string\n"
    "    return k(h(g(f(x))));\n"
    "  end Run;\n"
    "end G10482;\n"
    "public class Program10482\n"
    "  public static method Main(): int\n";

const char* kChain4Call =
    "    Console.WriteLine(G10482.Run(lambda(v) => v * 10, lambda(r) => r + 1, "
    "lambda(s) => s + 2, lambda(u) => u.ToString(), 3));\n";

// The IMPORTED twin of the chain: the same callee declared in another module,
// so the phase-2 pass runs over an IMPORTED generic callee (§2.8.2 clause 1:
// an imported declaration has the SAME surface as the declaration it was
// exported from).  #10483's fix made that channel work for the TWO-lambda
// chain; the THREE-lambda chain reached it through the same guard.
const char* kLib10482 =
    "module U10482; "
    "public class G10482 "
    "  public static method Run<T, R, S>(f: (T) -> R, g: (R) -> S, "
    "h: (S) -> string, x: T): string "
    "    return h(g(f(x))); "
    "  end Run; "
    "end G10482;";

JitResult runImportedChain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10482; "
        "import System; "
        "import U10482; "
        "public class Program10482 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10482;";
    return runAotModulesChecked({ModuleSource{"U10482", kLib10482},
                                  ModuleSource{"M10482", mainSrc}},
                                 "M10482");
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10482(const JitResult& r) {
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
void didNotCrash10482(const JitResult& r, int exitCode,
                      const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10482(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10482(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10482(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean10482(const JitResult& r, int exitCode,
                       const std::string& out) {
    didNotCrash10482(r, exitCode, out);
    assertNoLeak10482(r);
}

}  // namespace

// ROW 1 — the issue's literal repro: the THREE-lambda in-order chain.  Every
// lambda of the chain is typed: `f` as `(int) -> int`, `g` as `(int) -> int`,
// `h` as `(int) -> string` — so the program prints `31`.
//
// Base: compiles CLEAN and prints an EMPTY line (the lambdas were lowered at
// the placeholder).
BEZEL_TEST(lambda_phase2_three_lambda_chain_10482,
           a_three_lambda_in_order_chain_types_every_lambda_14_5) {
    const JitResult r =
        runAotChecked(std::string(kChainHead) + kChainCall + kChainTail);
    expectClean10482(r, 0, "31\n");
}

// ROW 2 — the same call, 200 times: the §28.9 disposal obligation of every
// call is discharged and LeakSanitizer counts nothing.  Base: prints 200
// EMPTY lines.
BEZEL_TEST(lambda_phase2_three_lambda_chain_10482,
           the_three_lambda_chain_leaks_nothing_over_200_calls_14_5) {
    const JitResult r = runAotChecked(
        std::string(kChainHead) +
        "    for var i in 0..<200 do\n"
        "      Console.WriteLine(G10482.Run(lambda(v) => v * 10, "
        "lambda(r) => r + 1, lambda(s) => s.ToString(), 3));\n"
        "    end for;\n" +
        kChainTail);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "31\n";
    expectClean10482(r, 0, expected);
}

// ROW 3 — the IMPORTED twin: the same chain over a callee declared in
// another module (§2.8.2 clause 1 — an imported declaration has the same
// surface as the declaration it was exported from).  Base: compiles CLEAN
// and prints an EMPTY line.
BEZEL_TEST(lambda_phase2_three_lambda_chain_10482,
           an_imported_generic_callee_types_the_same_three_lambda_chain_14_5) {
    const JitResult r = runImportedChain(
        "    Console.WriteLine(G10482.Run(lambda(v) => v * 10, "
        "lambda(r) => r + 1, lambda(s) => s.ToString(), 3)); ");
    expectClean10482(r, 0, "31\n");
}

// ROW 4 — the FOUR-lambda chain: one link further along the same shape, so
// the phase-2 pass types four lambdas in source order and the program prints
// `33`.
//
// Base: compiles CLEAN and prints an EMPTY line.
BEZEL_TEST(lambda_phase2_three_lambda_chain_10482,
           a_four_lambda_in_order_chain_types_every_lambda_14_5) {
    const JitResult r =
        runAotChecked(std::string(kChain4Head) + kChain4Call + kChainTail);
    expectClean10482(r, 0, "33\n");
}
