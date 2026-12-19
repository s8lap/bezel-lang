// §14.5 *Interaction with overloading* / §22.6 *Generic candidates* (v0.361)
// — #10604: a CLOSED generic overload beside a closed non-generic one leaves
// the call's lambda UNTYPED (a SEGV, or malformed IR).
//
// THE RULES.
//   §14.5 (v0.361) *Interaction with overloading*: "Inference is per candidate
//   and precedes applicability: each generic candidate infers against the call
//   independently; a candidate whose inference fails is inapplicable and drops
//   out (the call then resolves among the remaining candidates as usual).
//   Surviving candidates enter §22.6 with their substituted signatures. A
//   non-generic candidate otherwise tied with a generic one wins (§22.6 — the
//   last comparison before ambiguity, after the defaulted-arity tie-break)."
//   §14.5 (v0.361) phase 2 (*Function-typed arguments, left to right*): "For
//   each lambda-literal argument in argument order: the bindings established so
//   far are substituted into its parameter's function type; if every parameter
//   position of the lambda is then closed, the lambda's parameters take those
//   types … the lambda's inferred return type then unifies against the
//   function type's return position, binding type parameters still free."
//   §22.6 (v0.361) *Generic candidates*: "When a non-generic candidate and a
//   generic candidate are both applicable, and neither the ranking below nor
//   the defaulted-arity tie-break separates them, the non-generic candidate is
//   selected — the specific declaration is the author's stated intent for
//   that argument shape."
//
// So the call is NOT ambiguous: the generic candidate's inference SUCCEEDS
// (T := int from the literal `3`, R := int from the first lambda's return),
// so it is APPLICABLE; the two candidates' SUBSTITUTED signatures coincide
// (`(int) -> int`, `(int) -> string`, `int`), so §22.6's non-generic
// preference selects the CLOSED overload — and the lambda is typed by the
// CHOSEN overload: `(int) -> int` and `(int) -> string`.
//
// THE DEFECT (#10604, MEASURED on the base `r30-c1` = a6ce46076).  The
// call-argument visitor — the pass that TYPES the call's lambda-literal
// arguments, which runs BEFORE the §22.6 resolution because the resolution
// ranks by the arguments' types — read the callee as the FIRST same-name
// member (the GENERIC one) and, because the overload set had SEVERAL
// §22.5-binding survivors, switched the whole §14.5 phase-2 machinery OFF
// (the comment there read "Several survivors keep the old path: §22.6 types
// the lambda per candidate, which this single pre-resolution visit cannot
// do").  The generic candidate's formal `(T) -> R` names the callee's own
// type parameters, so the lambda got NO target type: it was lowered at the
// placeholder.
//
//   * the issue's literal repro COMPILED and SEGFAULTED (exit 139, empty
//     stdout) — the second lambda's body was never typed, so it returned the
//     placeholder `0` where a `string` was expected;
//   * the same call over `long` arguments emitted MALFORMED IR ("Function
//     return type does not match operand type of return inst!") and the
//     compile failed;
//   * the IMPORTED (cross-module) twin SEGFAULTED the same way.
//
// THE FIX.  §14.5's *Interaction with overloading* asks for the inference to
// run PER CANDIDATE, so the phase-2 inference now runs for the generic
// candidate of the set even when the set has several survivors: the lambda is
// typed against that candidate's SUBSTITUTED formal, and the §22.6 resolution
// that runs after selects a candidate CONSISTENT with that typing — the
// non-generic one when the two substituted rows coincide (its formal IS the
// lambda's type), the generic one when they differ (its row IS the lambda's
// type, §14.5 phase 2 binding the lambda's return slot into it).
//
// THE ROWS.  All five are RED on the base (the `src/` file reverted, the test
// binary rebuilt, `--no-results-cache`): rows 1, 2, 3 and 5 SEGFAULT (exit
// 139, empty stdout) and row 4's compile fails with the malformed-IR error.
//
// The base-green controls — the GENERIC overload alone, the CLOSED overload
// alone, and the CLOSED overload declared FIRST (the swapped order) — are
// green on the base AND on the fix, so they pin nothing as regression rows
// (lane contract §7).  They travel as conformance-corpus candidates:
//   /var/tmp/bezel-scratch/r47-m96-10604/probes/corpus-candidates/
//     overload_closed_generic_only.bzl
//     overload_closed_only.bzl
//     overload_closed_declared_first.bzl

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModules;

namespace {

// The issue's literal repro, VERBATIM — the generic overload declared FIRST,
// the closed one beside it, and the call with two un-annotated lambdas.
//
// The reading: `x := 3` binds `T := int` (§14.5 phase 1), the first lambda's
// return (`v * 10` = 30) binds `R := int` (§14.5 phase 2), so the generic
// candidate's substituted signature is `(int) -> int`, `(int) -> string`,
// `int` — the closed candidate's signature exactly.  §22.6's non-generic
// preference selects the closed overload, so the program prints
// `"closed:" + g(f(3))` = `"closed:" + (30 + 1)` = `closed:31`.
const char* kRepro =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string\n"
    "    return \"open:\" + g(f(x));\n"
    "  end Fwd;\n"
    "  public static method Fwd(f: (int) -> int, g: (int) -> string, x: int): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.Fwd(lambda(v) => v * 10, "
    "lambda(r) => (r + 1).ToString(), 3));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same call, 200 times: every call's §28.9 disposal obligation is
// discharged and LeakSanitizer counts nothing.
const char* kLoop =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string\n"
    "    return \"open:\" + g(f(x));\n"
    "  end Fwd;\n"
    "  public static method Fwd(f: (int) -> int, g: (int) -> string, x: int): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    for var i in 0..<200 do\n"
    "      Console.WriteLine(G.Fwd(lambda(v) => v * 10, "
    "lambda(r) => (r + 1).ToString(), 3));\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The WIDE twin of the issue's repro (the issue's own second shape): the
// closed overload is over `long`, so the placeholder's default width (i32)
// does not match the call's — the base emitted MALFORMED IR and the compile
// failed ("Function return type does not match operand type of return
// inst!").  The closed overload still wins the tie, so the program prints
// `closed:31`.
const char* kWide =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string\n"
    "    return \"open:\" + g(f(x));\n"
    "  end Fwd;\n"
    "  public static method Fwd(f: (long) -> long, g: (long) -> string, x: long): string\n"
    "    return \"closed:\" + g(f(x));\n"
    "  end Fwd;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.Fwd(lambda(v) => v * 10L, "
    "lambda(r) => (r + 1).ToString(), 3L));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The IMPORTED twin: the same overload set declared in ANOTHER module, so
// the call-argument visitor runs over an IMPORTED generic callee (§2.8.2
// clause 1: "an imported declaration has the same surface").
const char* kLib =
    "module U10604; "
    "public class G "
    "  public static method Fwd<T, R>(f: (T) -> R, g: (R) -> string, x: T): string "
    "    return \"open:\" + g(f(x)); "
    "  end Fwd; "
    "  public static method Fwd(f: (int) -> int, g: (int) -> string, x: int): string "
    "    return \"closed:\" + g(f(x)); "
    "  end Fwd; "
    "end G;";

JitResult runImportedRepro() {
    const std::string mainSrc =
        "module M10604; "
        "import System; "
        "import U10604; "
        "public class Program "
        "  public static method Main(): int "
        "    Console.WriteLine(G.Fwd(lambda(v) => v * 10, "
        "lambda(r) => (r + 1).ToString(), 3)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    return runAotModules({ModuleSource{"U10604", kLib},
                          ModuleSource{"M10604", mainSrc}},
                         "M10604");
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText10604(const JitResult& r) {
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
void didNotCrash10604(const JitResult& r, int exitCode,
                      const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText10604(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak10604(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText10604(r);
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

} // namespace

// ROW 1 — the issue's literal repro: the CLOSED generic overload beside the
// closed non-generic one.  The lambda is typed by the CHOSEN overload (§22.6's
// non-generic preference), so the program prints `closed:31`.
//
// Base: compiles, SEGFAULTS (exit 139, empty stdout).
BEZEL_TEST(sema_overload_closed_generic_beside_closed_10604,
           a_closed_generic_overload_beside_a_closed_one_types_the_lambda_14_5) {
    auto r = runAot(kRepro);
    didNotCrash10604(r, 0, "closed:31\n");
}

// ROW 2 — the same call, 200 times: the §28.9 disposal obligation of every
// call is discharged, and LeakSanitizer counts nothing.
//
// Base: 200 SEGVs (exit 139, empty stdout).
BEZEL_TEST(sema_overload_closed_generic_beside_closed_10604,
           the_closed_generic_overload_leaks_nothing_over_200_calls_14_5) {
    auto r = runAot(kLoop);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "closed:31\n";
    didNotCrash10604(r, 0, expected);
    assertNoLeak10604(r);
}

// ROW 3 — the IMPORTED twin: the same overload set declared in another
// module (§2.8.2 clause 1 — an imported declaration has the same surface as
// the declaration it was exported from).
//
// Base: compiles, SEGFAULTS (exit 139, empty stdout).
BEZEL_TEST(sema_overload_closed_generic_beside_closed_10604,
           an_imported_closed_generic_overload_types_the_same_lambda_14_5) {
    auto r = runImportedRepro();
    didNotCrash10604(r, 0, "closed:31\n");
}

// ROW 4 — the WIDE twin: the closed overload is over `long`, so the
// placeholder's default width does not match the call's.  The base emitted
// MALFORMED IR and the compile failed; the lambda is typed by the chosen
// overload, so the program prints `closed:31`.
//
// Base: the compile fails ("IR verification failed (malformed IR emitted)").
BEZEL_TEST(sema_overload_closed_generic_beside_closed_10604,
           the_wide_closed_generic_overload_emits_no_malformed_ir_22_6) {
    auto r = runAot(kWide);
    didNotCrash10604(r, 0, "closed:31\n");
}

// ROW 5 — the same repro under the SANITIZER: the defect's visible face is a
// lambda lowered at the placeholder, so the generated code's own ABI (two
// closures, each with its own frame, called through the callee's
// monomorphized signature) is checked by AddressSanitizer and not merely
// observed through the printed number.
//
// Base: compiles, SEGFAULTS (exit 139, empty stdout).
BEZEL_TEST(sema_overload_closed_generic_beside_closed_10604,
           the_closed_generic_overload_runs_clean_under_the_sanitizer_14_5) {
    auto r = runAotChecked(kRepro);
    didNotCrash10604(r, 0, "closed:31\n");
    assertNoLeak10604(r);
}
