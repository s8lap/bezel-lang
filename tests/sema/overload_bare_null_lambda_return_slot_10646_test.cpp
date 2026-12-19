// fix #10646 (§22.6 *Lambda-literal arguments* / stage 3 "Applicability over
// the (substituted) signatures", §14.5 phase 2, §7.3, §5.1, v0.363).
//
// THE DEFECT. An overloaded call whose lambda argument has a BARE-NULL body
// was ACCEPTED even when every candidate's return slot was non-nullable:
//
//   * §22.6 *Lambda-literal arguments* (v0.363), verbatim: "A lambda literal
//     has no static type of its own; applicability and ranking at that
//     argument position are decided by its inferred return type. The lambda's
//     parameters take the candidate's (substituted) parameter types (§27.4)
//     and the body is typed (§27.3); the candidate is applicable at the
//     position when the lambda's inferred return type equals the candidate's
//     return slot, implicitly converts to it (§5.1), or binds it (§14.5 phase
//     2 - a return slot containing a free type parameter)".
//   * §14.5 phase 2 (v0.363), verbatim: "When the substituted return position
//     contains no free type parameter, the lambda's inferred return type must
//     equal it or implicitly convert to it (§5.1); otherwise the candidate is
//     inapplicable - this is the general admission rule for lambda-literal
//     arguments, stated with its ranking consequences in §22.6".
//   * §7.3 (v0.363), verbatim: "Assigning `null` to a non-nullable target is a
//     compile error." A bare-`null` lambda body contributes NO return binding
//     (§14.5 phase 2), so its inferred return type is the null sentinel, which
//     reaches a NULLABLE slot only.
//   * §22.6 stage 3 (v0.363): "If no candidate is applicable at all - no
//     candidate is reachable: a conversion §5.1 does not admit as implicit, a
//     parameter-count difference at a function-typed slot, a method-reference
//     formation that fails, or an inference that finds no binding - the call
//     is a compile error with no candidates cited, because no overload was
//     reachable."
//
// So each candidate of the issue's repro is ruled out: the generic candidate
// `F<T, K>(xs: Array<T>, key: (T) -> K, d: K)` binds `K := string` from the
// `d` argument (§14.5 phase 1), so its SUBSTITUTED slot is `(Box) -> string`,
// whose return is non-nullable and which a bare-`null` body does not reach;
// the non-generic candidate `F(xs: Array<Box>, key: (Box) -> string, d:
// string)` has the very same slot. Neither applies, so the call is an error.
//
// MEASURED on the base (`r30-c1` @ 8f64bfe5a): the issue's repro COMPILED and
// the generic candidate was selected with `K := string` - `key(xs[0])` returned
// `null` into the non-nullable `string` slot and `r.Length` dereferenced it
// ("AddressSanitizer: SEGV on unknown address 0x000000000008 ... in main").
// The single (non-overloaded) spelling of the same call was already refused
// ("the lambda body's returned value is nullable but the target type is
// non-nullable (§7)"), because the §27.3 target check is armed only for a SOLE
// named candidate (#6161) - only the OVERLOADED spelling escaped it.
//
// THE FIX. The applicability ladder of `resolveMethodOverload` judges a
// function-typed argument's lambda return against the candidate's SUBSTITUTED
// return slot: a bare-`null` body reaches a nullable slot only, so a candidate
// whose substituted slot is not nullable is INAPPLICABLE at that position.
// When every candidate is inapplicable, §22.6 stage 3 reports the house's own
// no-applicable-overload diagnostic (no new wording).
//
// A PROCEDURE slot (`-> ()`) is NOT judged by that rule: §22.6 says "for a
// procedure slot (`-> ()`), §27.3's value/procedure classification decides
// instead - an expression-bodied lambda whose body is not of type `()` is
// applicable at a procedure slot (`-> ()`) as §27.3's result-discarding
// procedure lambda and ranks converting there". The refusal therefore reads a
// VALUE slot only (fix-forward round 1; the rejected commit `5c375b080`
// reached a procedure slot and refused the spec's own example pair).
//
// THE ROWS.
//   1. the issue's literal repro - REFUSED (RED on the base: it compiled).
//   2. the same shape with a VALUE-type slot (`int`) - REFUSED (RED on the
//      base: it compiled).
//   3. the CONTROL: the nullable-return candidate must still be CHOSEN and the
//      program must still RUN - GREEN on both arms; it is RED under a fix that
//      refuses every lambda at a function-typed slot (an over-refusing fix).
//   4. the SPEC'S OWN EXAMPLE PAIR at a PROCEDURE slot - ADMITTED and it RUNS
//      (RED on the rejected commit `5c375b080`, which refused it; GREEN after
//      the fix-forward).
//
// The other controls of this lane - the single non-overloaded call and the
// method group over the same overload set - are in the lane's
// corpus-candidates directory, where the harvest lane turns them into corpus
// cases.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The house no-applicable-overload diagnostic (§22.6 stage 3). The wording is
// the compiler's own - the fix adds no text.
const char kNoApplicableOverload[] =
    "no overload of `F` is applicable to these arguments; every candidate "
    "would require a conversion that §5.1 does not admit as implicit (§22.6)";

// The issue's literal repro: the overloaded call with a bare-`null` lambda at
// a NON-NULLABLE return slot.
const char kIssueRepro[] =
    "module P;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n"
    "public static class Q\n"
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): K "
    "return key(xs[0]); end F;\n"
    "  public static method F(xs: Array<Box>, key: (Box) -> string, d: "
    "string): string return \"ok\"; end F;\n"
    "end Q;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var xs: Array<Box> := [new Box(\"ann\")];\n"
    "    var r := Q.F(xs, lambda(v) => null, \"x\");\n"
    "    Console.WriteLine(r.Length);\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape with a VALUE-type slot: `null` reaches no `int` slot either
// (§7.3).
const char kIntSlotRepro[] =
    "module P;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n"
    "public static class Q\n"
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): K "
    "return key(xs[0]); end F;\n"
    "  public static method F(xs: Array<Box>, key: (Box) -> int, d: int): int "
    "return 2; end F;\n"
    "end Q;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var xs: Array<Box> := [new Box(\"ann\")];\n"
    "    var r := Q.F(xs, lambda(v) => null, 1);\n"
    "    Console.WriteLine(r);\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the generic candidate is ruled out by the bare-`null` body (its
// substituted slot is `(Box) -> string`), so the NULLABLE candidate is chosen
// - and it is chosen at RUNTIME, which the count below observes: the nullable
// candidate returns `null`, the generic one returns its `d` argument.
const char kNullableCandidate[] =
    "module P;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n"
    "public static class Q\n"
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): K "
    "return d; end F;\n"
    "  public static method F(xs: Array<Box>, key: (Box) -> string?, d: "
    "string): string? return null; end F;\n"
    "end Q;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var xs: Array<Box> := [new Box(\"ann\")];\n"
    "      var r := Q.F(xs, lambda(v) => null, \"x\");\n"
    "      if r = null then total := total + 1; end if;\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The SPEC'S OWN EXAMPLE PAIR at a PROCEDURE slot (§22.6 *Lambda-literal
// arguments*): `M(f: () -> ())` beside `M(f: () -> int)`. The spec's own
// sentence: "`M(f: () -> ())` beside `M(f: () -> int)` on `M(lambda() => 42)`
// resolves to the second, exact where the first converts".
//
// This row uses a BARE-NULL body instead of `42`, so the `() -> int`
// candidate is ruled out (the null sentinel reaches no `int` slot, §7.3) and
// the PROCEDURE candidate is the one that applies - §22.6: "for a procedure
// slot (`-> ()`), §27.3's value/procedure classification decides instead - an
// expression-bodied lambda whose body is not of type `()` is applicable at a
// procedure slot (`-> ()`) as §27.3's result-discarding procedure lambda and
// ranks converting there". So the call is ADMITTED, the procedure candidate
// is selected, and it prints `1`.
//
// MEASURED: this row is RED on the rejected commit `5c375b080` (the refusal
// reached a procedure slot there, where a procedure slot's return is `Unit`
// and `Unit` is not nullable) and GREEN after the fix-forward narrowed the
// refusal to a VALUE slot.
const char kProcedureSlotExamplePair[] =
    "module P;\n"
    "public static class M\n"
    "  public static method Take(f: () -> ()): int\n"
    "    return 1;\n"
    "  end Take;\n"
    "  public static method Take(f: () -> int): int\n"
    "    return 2;\n"
    "  end Take;\n"
    "end M;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := M.Take(lambda() => null);\n"
    "    Console.WriteLine($\"{n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic the run captured, joined - the LSan summary is reported
// through the same channel.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// A REJECTION row: the program must not run, the front end must have reported
// an error at a real location, and the error must carry the house wording.
void expectRefused(const char* src, const char* needle) {
    JitResult r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

// A RUN row under the strict oracle: the program ran to completion, the
// sanitizer leg really ran, it exited with the program's own exit code, it
// printed exactly `out`, and neither AddressSanitizer nor LeakSanitizer
// fired.
void expectRan(const char* src, int exitCode, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_FALSE(sawSummary);
}

}  // namespace

// ── ROW 1 — THE ISSUE'S OWN REPRO ───────────────────────────────────────────
// §22.6 *Lambda-literal arguments* + stage 3, §14.5 phase 2, §7.3: no
// candidate applies, so the call is an error.
//
// Pre-fix: the program COMPILED (and the generic candidate was selected with
// `K := string`, so `r.Length` read a null pointer and the run SEGV'd).
// Post-fix: refused with the house no-applicable-overload diagnostic.
BEZEL_TEST(overload_bare_null_lambda_return_slot_10646,
           the_issue_repro_is_refused_with_the_no_applicable_overload_diag) {
    expectRefused(kIssueRepro, kNoApplicableOverload);
}

// ── ROW 2 — THE VALUE-TYPE SLOT TWIN ────────────────────────────────────────
// The same overload set with an `int` return slot: `null` reaches no `int`
// slot either (§7.3), so the same verdict is due.
//
// Pre-fix: the program COMPILED.
// Post-fix: refused with the house no-applicable-overload diagnostic.
BEZEL_TEST(overload_bare_null_lambda_return_slot_10646,
           the_value_type_slot_variant_is_refused_too) {
    expectRefused(kIntSlotRepro, kNoApplicableOverload);
}

// ── ROW 3 — CONTROL: the NULLABLE candidate is still chosen, and it RUNS ────
// §22.6 *Lambda-literal arguments*: the candidate whose SUBSTITUTED return
// slot is nullable (`string?`) is the one a bare-`null` body reaches, so it
// applies and it is the one selected. The count is the RUNTIME observation of
// that selection: the nullable candidate returns `null` (200 times), the
// generic one returns its `d` argument.
//
// Pre-fix: 200 as well - the control is GREEN on both arms.
// Post-fix: 200.
//
// It is RED under a plausible wrong fix: one that refuses EVERY lambda at a
// function-typed slot (an over-refusing fix) rejects this program, and one
// that picks the generic candidate prints 0.
BEZEL_TEST(overload_bare_null_lambda_return_slot_10646,
           control_the_nullable_return_candidate_is_still_chosen_and_runs) {
    expectRan(kNullableCandidate, 0, "200\n");
}

// ── ROW 4 — THE SPEC'S OWN EXAMPLE PAIR AT A PROCEDURE SLOT ─────────────────
// §22.6 *Lambda-literal arguments*: "for a procedure slot (`-> ()`), §27.3's
// value/procedure classification decides instead - an expression-bodied
// lambda whose body is not of type `()` is applicable at a procedure slot
// (`-> ()`) as §27.3's result-discarding procedure lambda and ranks
// converting there". A bare-`null` body is not of type `()`, so the
// procedure-slot candidate IS applicable - and with the `() -> int` candidate
// ruled out (§7.3), it is the one selected.
//
// The row is RED on the rejected commit `5c375b080` (which refused the
// procedure slot) and GREEN after the fix-forward.
BEZEL_TEST(overload_bare_null_lambda_return_slot_10646,
           the_spec_example_pair_at_a_procedure_slot_is_admitted_and_runs) {
    expectRan(kProcedureSlotExamplePair, 0, "1\n");
}
