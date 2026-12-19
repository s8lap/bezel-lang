// fix #10797 (§22.6 *Lambda-literal arguments* / §14.5 phase 2 / §27.3
// *Admission at a target-typed non-call position* / §7.3, v0.363).
//
// THE DEFECT. A call to an OVERLOADED name whose §22.5 arity filtering leaves
// exactly ONE candidate was judged against the WRONG member of the overload
// set — the PRE-RESOLUTION one the name lookup found (the generic member, in
// the common shape), not the survivor the §22.6 resolution picks. Two guards
// therefore missed the shape:
//
//   * the §27.3 TARGET CHECK — the one that judges a lambda's body against
//     the target's return slot — is armed only for a SOLE NAMED candidate
//     (`isSoleNamedCandidate`, #6161). The name here has TWO members, so it
//     stood down even though the resolution is NOT ambiguous: the arity
//     filtering left one candidate, and that candidate IS the pick;
//   * #8394's own bail — with the generic member still in hand, the
//     function-typed formal was never threaded at all (the generic member's
//     `(T) -> K` hits the bail; the survivor's `(Box) -> string` was never
//     read).
//
// The consequence: a bare-`null` lambda body at the survivor's NON-NULLABLE
// return slot was never judged, the null reached the slot, and the program
// SEGV'd.
//
// THE SPEC.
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
//     inapplicable".
//   * §7.3 (v0.363), verbatim: "Assigning `null` to a non-nullable target is a
//     compile error." A bare-`null` body contributes NO return binding
//     (§14.5 phase 2), so its inferred return type is the null sentinel, which
//     reaches a NULLABLE slot only.
//   * §27.3 *Admission at a target-typed non-call position* (v0.363): "the
//     body is typed, and its inferred return type must equal the target's
//     return slot or implicitly convert to it (§5.1); otherwise the lambda is
//     a compile error at the position".
//
// MEASURED on the base (`r30-c1` @ `d9faa03d1`): the issue's repro COMPILED
// with no diagnostic and, under ASan, died with "AddressSanitizer: SEGV on
// unknown address 0x000000000008 ... in main" — the null reached the
// `string` slot and `r.Length` dereferenced it. The `int`-slot twin was also
// accepted and printed a silently wrong value. The SOLE-NAMED spelling of the
// same call was already refused, with the house §7 sentence: "the lambda
// body's returned value is nullable but the target type is non-nullable (§7)".
//
// THE FIX (in `src/sema/ExprTypecheck_Exprs.cpp`, the pre-resolution visit):
//   * the swap to the arity survivor is the RESOLUTION'S PICK, generic or not
//     — #8394 armed it for a generic survivor only, because phase 2's generic
//     typing is what it needed it for;
//   * the §27.3 target check's ambiguity guard asks whether the RESOLUTION is
//     ambiguous (one candidate survived the §22.5 binding and the §14.5
//     inference-failure drop), not whether the NAME is overloaded.
//
// The lone candidate is therefore judged EXACTLY as the sole-named candidate
// is judged, and the diagnostic is the compiler's own — the fix adds no text.
//
// THE ROWS.
//   1. the issue's literal repro - REFUSED (RED on the base: it compiled).
//   2. the same shape with a VALUE-type slot (`int`) - REFUSED (RED on the
//      base: it compiled and printed a wrong value).
//   3. the CONTROL: the NULLABLE-slot survivor must still be ADMITTED and the
//      program must still RUN - GREEN on both arms; it is RED under a fix
//      that refuses every lambda at a function-typed slot (an over-refusing
//      fix) and under one that reads the wrong member's slot.
//
// The other controls of this lane - the sole-named spelling, the fully
// overloaded spelling, the method group and the non-null lambda body - are in
// the lane's corpus-candidates directory, where the harvest lane turns them
// into corpus cases.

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

// The house §27.3 target-check diagnostic, as the SOLE-NAMED spelling of the
// same call already reports it. The wording is the compiler's own - the fix
// adds no text.
const char kNullBodyAtNonNullableSlot[] =
    "the lambda body's returned value is nullable but the target type is "
    "non-nullable (§7)";

// The issue's literal repro: the OVERLOADED name whose §22.5 arity filtering
// leaves ONE candidate, called with a bare-`null` lambda at that candidate's
// NON-NULLABLE return slot.
const char kIssueRepro[] =
    "module P;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n"
    "public static class Q\n"
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): K "
    "return key(xs[0]); end F;\n"
    "  public static method F(xs: Array<Box>, key: (Box) -> string): string "
    "return key(xs[0]); end F;\n"
    "end Q;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var xs: Array<Box> := [new Box(\"ann\")];\n"
    "    var r := Q.F(xs, lambda(v) => null);\n"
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
    "  public static method F(xs: Array<Box>, key: (Box) -> int): int return "
    "7; end F;\n"
    "end Q;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var xs: Array<Box> := [new Box(\"ann\")];\n"
    "    var r := Q.F(xs, lambda(v) => null);\n"
    "    Console.WriteLine(r + 1);\n"
    "  end Main;\n"
    "end Program;\n";

// The CONTROL: the lone survivor's slot is NULLABLE (`string?`), so the
// bare-`null` body reaches it (§5.1's nullable conversions, §14.5 phase 2)
// and the call is ADMITTED. The count below is the RUNTIME observation: the
// survivor returns the key's result, which is the null the lambda produced.
const char kNullableSlotSurvivor[] =
    "module P;\n"
    "public class Box\n"
    "  public Name: string;\n"
    "  public constructor(n: string) Name := n; end constructor;\n"
    "end Box;\n"
    "public static class Q\n"
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K, d: K): K "
    "return key(xs[0]); end F;\n"
    "  public static method F(xs: Array<Box>, key: (Box) -> string?): string? "
    "return key(xs[0]); end F;\n"
    "end Q;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0 ..< 200 do\n"
    "      var xs: Array<Box> := [new Box(\"ann\")];\n"
    "      var r := Q.F(xs, lambda(v) => null);\n"
    "      if r = null then total := total + 1; end if;\n"
    "    end for;\n"
    "    Console.WriteLine($\"{total}\");\n"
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
// §22.6 *Lambda-literal arguments* + §14.5 phase 2 + §27.3 + §7.3: the lone
// survivor's substituted return slot is non-nullable, the bare-`null` body
// does not reach it, so the candidate is inapplicable and the call is an
// error — with the house §7 sentence the SOLE-NAMED spelling already reports.
//
// Pre-fix: the program COMPILED and the run SEGV'd (the null reached the
// `string` slot).
// Post-fix: refused with the house §7 diagnostic.
BEZEL_TEST(lone_candidate_bare_null_lambda_return_slot_10797,
           the_issue_repro_is_refused_with_the_nullability_diag) {
    expectRefused(kIssueRepro, kNullBodyAtNonNullableSlot);
}

// ── ROW 2 — THE VALUE-TYPE SLOT TWIN ────────────────────────────────────────
// The same overload set with an `int` return slot: `null` reaches no `int`
// slot either (§7.3), so the same verdict is due.
//
// Pre-fix: the program COMPILED and printed a silently wrong value.
// Post-fix: refused with the house §7 diagnostic.
BEZEL_TEST(lone_candidate_bare_null_lambda_return_slot_10797,
           the_value_type_slot_variant_is_refused_too) {
    expectRefused(kIntSlotRepro, kNullBodyAtNonNullableSlot);
}

// ── ROW 3 — CONTROL: the NULLABLE-slot survivor is still ADMITTED, and RUNS ──
// §14.5 phase 2 + §5.1: a bare-`null` body reaches a NULLABLE slot, so the
// lone survivor applies and the call is admitted. The count is the RUNTIME
// observation of that: the survivor returns the key's result — the null the
// lambda produced — 200 times.
//
// Pre-fix: 200 as well - the control is GREEN on both arms.
// Post-fix: 200.
//
// It is RED under a plausible wrong fix: one that refuses EVERY lambda at a
// function-typed slot (an over-refusing fix) rejects this program, and one
// that reads the OTHER member's slot (the generic member's free `K`) types
// the lambda against an unresolved slot and the count is not 200.
BEZEL_TEST(lone_candidate_bare_null_lambda_return_slot_10797,
           control_the_nullable_slot_survivor_is_still_admitted_and_runs) {
    expectRan(kNullableSlotSurvivor, 0, "200\n");
}
