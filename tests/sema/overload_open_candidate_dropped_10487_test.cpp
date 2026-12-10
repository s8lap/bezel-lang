// §14.5 *Interaction with overloading* / §22.6 (v0.361) — #10487: an OPEN
// generic overload beside a closed non-generic one is dropped, and the call
// binds the closed one.
//
// THE RULES.
//   §14.5 (v0.361) *Interaction with overloading*: "Inference is per
//   candidate and precedes applicability: each generic candidate infers
//   against the call independently; a candidate whose inference fails is
//   inapplicable and drops out (the call then resolves among the remaining
//   candidates as usual). Surviving candidates enter §22.6 with their
//   substituted signatures. A non-generic candidate otherwise tied with a
//   generic one wins (§22.6 — the last comparison before ambiguity, after
//   the defaulted-arity tie-break)."
//   §14.5 (v0.361) phase 2: "If a lambda's parameter positions are still
//   open after this phase, inference fails: annotate the lambda's parameters
//   or supply explicit type arguments."
//   §22.6 (v0.361): a generic candidate whose ranked row still names one of
//   its own type parameters is inapplicable.
//
// THE DEFECT (#10487, MEASURED on the base `r30-c1` @ 7818b116a).  The
// issue's literal repro COMPILED and SEGFAULTED (exit 139).  The call
// `G.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3)` names two
// overloads: the generic `Run<T, R>(g: (R) -> string, f: (T) -> R, x: T)`
// and the closed `Run(g: (int) -> string, f: (int) -> int, x: int)`.
//
//   * The GENERIC candidate cannot be typed: `R` is free at the FIRST
//     lambda's turn (§14.5 phase 2, the #10073 ruling) — only the LATER
//     lambda's return binds it, and the phase never reaches back.  So its
//     inference FAILS and §22.6 drops it.
//   * The CLOSED candidate survives, and under it the two lambdas type as
//     `(int) -> string` and `(int) -> int`.
//
// The §22.6 resolution already applied that rule (its `inferenceFailed`
// vector: "a generic candidate whose ranked row still names one of its own
// type parameters"), so the RESOLUTION bound the closed overload — MEASURED:
// the same call with the lambdas ANNOTATED prints `closed:30`.  But the
// call-argument visitor — the pass that TYPES the call's lambda-literal
// arguments, which runs BEFORE the resolution, because the resolution ranks
// by the arguments' types — typed the lambda against the FIRST same-name
// member (the generic one), whose formal `(R) -> string` leaves `R` free:
// the lambda stayed UNTYPED and was lowered at the placeholder.
//
// THE FIX.  The visitor now picks the candidate the resolution picks: the
// §22.5-binding survivors are filtered by the same inference-failure rule
// §14.5 states (a candidate whose own type parameter is named at a formal a
// lambda-literal argument binds, and which no self-determined argument
// binds, cannot have that lambda's positions closed, so its inference fails
// and it drops out), and the one that remains is the candidate the lambda is
// typed against.
//
// THE ROWS.  Both are RED on the base (the `src/` files reverted, the test
// binary rebuilt, `--no-results-cache`): the program COMPILES and SEGFAULTS
// (exit 139, empty stdout), so the expected `closed:30` is not there.
//
// The base-green controls — the SAME call with the lambdas ANNOTATED (the
// generic candidate is then APPLICABLE and the tie-break picks the closed
// one), the GENERIC-ONLY overload set (the #10073 rejection), and the closed
// overload declared FIRST — are green on the base AND on the fix, so they pin
// nothing as regression rows (lane contract §7).  They travel as
// conformance-corpus candidates:
//   /var/tmp/bezel-scratch/r45-m114-lambda-infer-xmod-open/probes/corpus-candidates/
//     overload_open_candidate_annotated.bzl
//     overload_generic_only_rejected.bzl
//     overload_closed_declared_first.bzl

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot — AOT harness
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's literal repro: the OPEN generic overload declared FIRST, the
// CLOSED one beside it.  The generic one's `R` is free at the first lambda's
// turn, so §14.5 phase 2 fails and §22.6 drops it; the closed one binds.
const char* kRepro =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string\n"
    "    return \"open:\" + g(f(x));\n"
    "  end Run;\n"
    "  public static method Run(g: (int) -> string, f: (int) -> int, x: int): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Run;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same call, 200 times: every call's §28.9 disposal obligation is
// discharged and LeakSanitizer counts nothing.
const char* kLoop =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Run<T, R>(g: (R) -> string, f: (T) -> R, x: T): string\n"
    "    return \"open:\" + g(f(x));\n"
    "  end Run;\n"
    "  public static method Run(g: (int) -> string, f: (int) -> int, x: int): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Run;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    for var i in 0..<200 do\n"
    "      Console.WriteLine(G.Run(lambda(r) => r.ToString(), lambda(v) => v * 10, 3));\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10487(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash10487(const JitResult& r, int exitCode,
                      const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10487(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10487(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10487(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_FALSE(sawSummary);
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

} // namespace

// ROW 1 — the issue's literal repro: the OPEN generic overload beside the
// CLOSED one.  Base: compiles, SEGFAULTS (exit 139, empty stdout).
// Fixed: `closed:30`.
BEZEL_TEST(sema_overload_open_candidate_dropped_10487,
           an_open_generic_overload_beside_a_closed_one_drops_out_14_5) {
    auto r = runAot(kRepro);
    didNotCrash10487(r, 0, "closed:30\n");
}

// ROW 2 — the same call, 200 times: the §28.9 disposal obligation of every
// call is discharged, and LeakSanitizer counts nothing.  Base: 200 SEGVs.
BEZEL_TEST(sema_overload_open_candidate_dropped_10487,
           the_dropped_overload_leaks_nothing_over_200_calls_14_5) {
    auto r = runAot(kLoop);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "closed:30\n";
    didNotCrash10487(r, 0, expected);
    assertNoLeak10487(r);
}
