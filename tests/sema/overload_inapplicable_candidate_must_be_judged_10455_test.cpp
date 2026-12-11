// Sema — #10455 fix-forward / §22.6 step 3 "Applicability over the
// (substituted) signatures", §5.1, §12.9, §14.5 phase 1 (v0.361).
//
// THE DEFECT. §22.6 (v0.361), *Implicit conversions and tie-breaking*,
// step 3: "Applicability over the (substituted) signatures" — a candidate is
// applicable iff EVERY argument is implicitly convertible to its
// (substituted) parameter. Dropping the candidates that are certainly
// inapplicable does not make the REST applicable: each one still has to be
// judged, and when none of them applies, §22.6 stage 3 makes the call an
// ERROR.
//
//     public static method F(xs: Array<string>, s: string): int
//     public static method F<T>(xs: Array<T>, s: int): int
//     ...
//     Console.WriteLine(Q.F(xs, "z"));       // xs: Array<Animal>
//
// The non-generic candidate is certainly inapplicable — §12.9 makes `Array`
// invariant in its element, so `Array<Animal>` does not convert to
// `Array<string>`, and §5.1 admits no such conversion. The generic
// candidate's substituted signature is `(Array<Animal>, int)` — and the
// `"z"` argument is a `string`, which §5.1 does NOT convert to `int`. So
// the generic candidate is inapplicable TOO, no candidate applies, and the
// call is an error.
//
// MEASURED on the branch tip this lane started from: the call COMPILED (and
// with a `return s` in `F<T>` the compiler died on invalid IR — a `string`
// returned as an `int`). The pre-fix code marked every candidate that was
// not certainly inapplicable APPLICABLE although the applicability grid had
// judged NOTHING, so an unjudged candidate that was also inapplicable won
// the call and the argument check never ran again.
//
// THE FIX is in `resolveMethodOverload` (src/sema/ExprTypecheck_Calls.cpp):
// the undecidable arm's `reaches` ladder (#10511) judges EVERY argument of
// every candidate on its substituted signature, so a candidate whose argument
// certainly does not reach its parameter — a `string` at `int`, an `Array`
// at a user generic head `Wrap<T>` it can never reach — fails, and when every
// candidate fails the call is the §22.6 stage-3 error.
//
// ORACLE. `runAot`. Each row asserts that the program is REJECTED at compile
// time, with the §22.6 stage-3 error and the §5.1 diagnostic, at a real
// source location.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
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

// The program is REJECTED at compile time — it never runs — with the §22.6
// stage-3 "no overload applies" error and the §5.1 diagnostic on the argument
// the selected candidate cannot reach (`argName`), at a real location.
//
// INTEGRATION (r45-c-m40m55): over #10511's `reaches` ladder the undecidable
// arm reports the stage-3 sentence itself, and the per-argument §5.1 report
// names the argument the call reaches FURTHEST — `s` for `c15` (the generic
// candidate fails at its second argument), where the base named `xs` (the
// non-generic candidate's first). The verdict (REJECTED) is unchanged.
void rejectedWithConvertibilityError(const JitResult& r,
                                     const std::string& argName) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no overload of `F` is applicable to these arguments"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ("the argument `" + argName +
            "` to call to `F` has a type that is not "
            "implicitly convertible to the target type (§5.1)")
               .c_str()));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The program never ran, so no sanitizer report can name it.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// The classes the two repros need: the element type the argument carries,
// and the user generic class the second repro's generic candidate declares.
const char* kClasses =
    "public class Animal "
    "  public Name: string; "
    "  public constructor(n: string) Name := n; end constructor; "
    "end Animal; "
    "public class Wrap<T> "
    "  public V: T; "
    "  public constructor(v: T) V := v; end constructor; "
    "end Wrap; ";

}  // namespace

// ── THE REVIEW'S PROBE `c15` ────────────────────────────────────────────────
// The non-generic candidate is inapplicable (§12.9 invariance); the generic
// candidate's substituted signature is `(Array<Animal>, int)` and the `"z"`
// argument is a `string`, so it is inapplicable too (§5.1). No candidate
// applies: §22.6 stage 3 makes the call an error.
//
// MEASURED on the branch tip this lane started from: the call COMPILED and
// the program printed `2`.
BEZEL_TEST(overload_inapplicable_candidate_must_be_judged_10455,
           primitive_argument_does_not_reach_the_generic_candidate_spec_22_6) {
    JitResult r = runAot(
        "module M10455FF; " + std::string(kClasses) +
        "public static class Q "
        "  public static method F(xs: Array<string>, s: string): int "
        "    return 1; "
        "  end F; "
        "  public static method F<T>(xs: Array<T>, s: int): int "
        "    return 2; "
        "  end F; "
        "end Q; "
        "public class Program "
        "  public static method Main() "
        "    var xs: Array<Animal> := [new Animal(\"a\")]; "
        "    Console.WriteLine(Q.F(xs, \"z\")); "
        "  end Main; "
        "end Program; ");
    rejectedWithConvertibilityError(r, "s");
}

// ── THE REVIEW'S PROBE `c12` ────────────────────────────────────────────────
// The same shape with an `out` parameter and a USER generic class: the
// generic candidate's substituted signature is `(Wrap<Animal>, out int)` and
// the argument is an `Array<Animal>` — a built-in collection that reaches no
// `Wrap<Animal>` — so it is inapplicable too.
//
// MEASURED on the branch tip this lane started from: the call COMPILED and
// the program printed `2` — an `Array` was passed where a `Wrap<T>` was
// required.
BEZEL_TEST(overload_inapplicable_candidate_must_be_judged_10455,
           array_argument_does_not_reach_the_user_generic_candidate_spec_12_9) {
    JitResult r = runAot(
        "module M10455FF; " + std::string(kClasses) +
        "public static class Q "
        "  public static method F(xs: Array<string>, out r: int): int "
        "    r := 1; "
        "    return 1; "
        "  end F; "
        "  public static method F<T>(xs: Wrap<T>, out r: int): int "
        "    r := 1; "
        "    return 2; "
        "  end F; "
        "end Q; "
        "public class Program "
        "  public static method Main() "
        "    var xs: Array<Animal> := [new Animal(\"a\")]; "
        "    Console.WriteLine(Q.F(xs, out var r)); "
        "  end Main; "
        "end Program; ");
    rejectedWithConvertibilityError(r, "xs");
}
