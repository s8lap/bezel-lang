// fix #10632 (§14.5 phase 2 / phase 3, v0.363) — a type parameter a lambda
// argument's formal mentions in its PARAMETER slot stays UNBOUND, and the
// call is ACCEPTED.
//
// THE SPEC (docs/Bezel_Language_Spec.md, v0.363).  §14.5 phase 2:
//
//   "2. Function-typed arguments, left to right. For each lambda-literal
//    argument in argument order: the bindings established so far are
//    substituted into its parameter's function type; if every parameter
//    position of the lambda is then closed, the lambda's parameters take
//    those types … If a lambda's parameter positions are still open after
//    this phase, inference fails: annotate the lambda's parameters or
//    supply explicit type arguments."
//
// §14.5 phase 3:
//
//   "A type parameter that remains unbound — it appears in no self-determined
//    argument position and no target context supplies it — is a compile
//    error naming the parameter: supply explicit type arguments, or give the
//    call a target (assign to a typed local, or return it from a method with
//    a declared return type)."
//
// THE DEFECT.  A callee type parameter that a LAMBDA argument's formal
// mentions in its PARAMETER slot can be bound by NOTHING:
//
//   * §14.5 phase 1 unifies "a function-typed parameter … each parameter slot
//     against the argument's slot in order, the return slot against the
//     return slot" — and an unannotated lambda argument has no
//     self-determined function type in phase 1 ("a lambda's ANNOTATED
//     parameter types" are the self-determined part), so a function-typed
//     formal's PARAMETER slot binds nothing;
//   * §14.5 phase 2 binds "the lambda's inferred return type … against the
//     function type's RETURN position", which names no such parameter.
//
// So a parameter mentioned ONLY in such a slot stays unbound, no target
// context supplies it (the callee's declared return type does not mention
// it), and the call must be REJECTED — by phase 2's closing sentence and by
// phase 3's unbound-parameter error.  The compiler accepted it instead: the
// phase-3 check leaves the verdict undecided for that shape and the
// §14.5 phase-2 pass's own report is gated on a premise that is false here
// ("a call whose open parameter is bound by NOTHING is already rejected by
// the call's own inference"), so the lambda was left UNTYPED, lowered at the
// placeholder, and the program compiled clean and ran.
//
// MEASURED on the base (`r30-c1`): the issue's literal repro COMPILED CLEAN
// and the program RAN, printing `0` — no diagnostic at all.
//
// THE FIX.  The call-argument visitor's §14.5 phase-2 pass now reports the
// phase-2 failure at the lambda whose substituted parameter type is still
// open at its own turn, for every shape whose open parameter no argument and
// no target context can bind.  The diagnostic is #10073's, unchanged (the
// same §14.5 phase-2 wording and the same remedies) — §14.5 phase 2's
// closing sentence names exactly those remedies ("annotate the lambda's
// parameters or supply explicit type arguments").
//
// THE BOUND OF THE FIX (round 2).  "Unbound" is decided against the call's
// own COMPLETE phase-1 binding set.  §14.5's phase order completes phase 1
// over ALL the arguments BEFORE phase 2 starts, and §14.5 phase 1 makes "a
// lambda's ANNOTATED parameter types" self-determined — so a LATER lambda's
// annotated parameter type binds the callee's type parameter before the
// EARLIER lambda's turn, and closes that lambda's parameter position.  The
// first version of this fix decided "unbound" from the phase-2 pass's own
// PARTIAL map (which skipped later lambda arguments wholesale, so it missed
// their phase-1 annotation binding) and REFUSED a legal programme with a
// diagnostic that said the parameter "is still free at this argument's turn"
// — a falsehood.  Row 7 is that programme, and it is RED under that version.
//
// THE ROWS.  Rows 1, 2, 3, 5 and 6 are RED on the base: those programs
// COMPILE CLEAN there (so `failedAtCompileTimeWithRealLocation` is false and
// the row fails).  Rows 4 and 7 are the suite's TWO base-green controls: row 4
// is the admitting twin of the repro (the lambda's parameter ANNOTATED) — it
// compiles, runs 200 iterations, and leaks nothing, and it is RED under a
// plausible wrong fix (one that rejects every lambda whose formal mentions a
// type parameter, or one that ignores the annotation); row 7 is the
// OVER-REJECTION guard (a later lambda's annotated parameter type binds the
// parameter), and it is RED under a fix that reads a partial binding map.
//
// The other admitting twins are base-green controls, so they are NOT gtest
// rows (lane contract §7); they live in the lane's corpus-candidates
// directory:
//   /var/tmp/bezel-scratch/r47-m60-10632/probes/corpus-candidates/
//     open_param_slot_annotated_lambda.bzl
//     open_param_slot_explicit_type_arguments.bzl
//     open_param_slot_target_supplies.bzl
//     open_param_slot_bound_by_another_argument.bzl
//     open_param_slot_nested_generic_calls.bzl
//     open_param_slot_stdlib_linq.bzl

#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "support/aot_result_asserts.hpp"   // failedAtCompileTimeWithRealLocation
#include "test_harness.hpp"

#include <iostream>
#include <regex>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's OWN repro, verbatim (issue #10632):
//
//   module M;
//   import System;
//   public class G
//     public static method F<T>(f: (T) -> string): int
//       return 0;
//     end F;
//   end G;
//   public class Program
//     public static method Main(): int
//       Console.WriteLine(G.F(lambda(v) => v.ToString()).ToString());
//       return 0;
//     end Main;
//   end Program;
//
// `T` is mentioned ONLY in the formal's PARAMETER slot (`(T) -> string`), the
// lambda that occupies that slot is unannotated, and nothing else binds `T`.
const char* kIssueRepro =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method F<T>(f: (T) -> string): int\n"
    "    return 0;\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.F(lambda(v) => v.ToString()).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same repro with the call inside a 200-pass loop.  On the pre-fix base
// this program COMPILES and RUNS (it prints 200 lines); with the fix it is
// rejected before it runs, so the loop never executes and nothing is
// printed.
const char* kIssueReproLoop200 =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method F<T>(f: (T) -> string): int\n"
    "    return 0;\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    for var i in 0..<200 do\n"
    "      Console.WriteLine(G.F(lambda(v) => v.ToString()).ToString());\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape with a TWO-PARAMETER formal (`(T, int) -> string`): the
// open position is the first slot, the second slot is closed, and the call
// is rejected the same way.
const char* kTwoParamFormal =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method F<T>(f: (T, int) -> string): int\n"
    "    return 0;\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.F(lambda(v, n) => v.ToString()).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The SAME call written with a NAMED argument (`f := lambda(v) => …`).
// §22.5 binds a named argument to its parameter; the open position is the
// same one, so the call is rejected the same way — and the named call's
// own remedy ("or write the argument that binds `T` first") is NOT given
// here, because NO argument binds `T`: there is no argument to write
// first.
const char* kNamedCall =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method F<T>(f: (T) -> string): int\n"
    "    return 0;\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.F(f := lambda(v) => v.ToString()).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The SAME call, but the element argument is a COLLECTION LITERAL and the
// lambda's body binds the OTHER type parameter.
//
// §14.5 phase 1: "neither is a collection literal argument, which has no
// standalone type (§15.4), and like `null` it contributes no binding" — so the
// literal binds NOTHING, `T` stays unbound, the lambda's parameter position
// `(T)` is still open at its own turn, and §14.5 phase 2's closing sentence
// fires.  This is the shape of the two rule-corpus cases `s14_5_5301` and
// `s14_5_5303`, whose banked `run` expectation contradicted their own cited
// rule (they are re-banked `reject` by this change).
const char* kCollectionLiteralElement =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method F<T, K>(xs: Array<T>, key: (T) -> K): int\n"
    "    return 0;\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.F(xs := [1], key := lambda(v) => 2).ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The OVER-REJECTION guard (the suite's second base-green control): the
// LATER lambda's ANNOTATED parameter type binds `T`.
//
// §14.5 phase 1 makes "a lambda's annotated parameter types" self-determined,
// and §14.5's phase order completes phase 1 over ALL the arguments BEFORE
// phase 2 starts — so the later lambda's `b: int` binds `T := int` before the
// EARLIER lambda's turn, and the earlier lambda's parameter position `(T)` is
// CLOSED there: §14.5 phase 2 does not fail.
//
// The earlier lambda's body READS THE DATA: `a.ToString()` only type-checks if
// `a` is an `int`, i.e. if the later annotation really closed the position.
// So the row is RED under a fix that decides "the parameter is unbound" from
// a PARTIAL view of the call's inference state (the one this change replaces).
const char* kLaterAnnotatedLambda =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method F<T>(f: (T) -> string, g: (T) -> string): string\n"
    "    return \"ok\";\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\n"
    "      G.F(lambda(a) => a.ToString(), lambda(b: int) => b.ToString()));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The admitting twin: the SAME call with the lambda's parameter ANNOTATED.
// §14.5 phase 1 makes "a lambda's annotated parameter types" self-determined,
// so the annotation binds `T` (`T := int`) and the lambda's parameter
// position is closed — §14.5 phase 2's closing sentence does not fire.
//
// The body `v.ToString()` READS THE DATA THE FIX HANDLES: it only type-checks
// if the annotation was honoured and `v` is an `int`; a fix that ignored the
// annotation (or that left the lambda untyped) would make this program fail
// to compile, so the row is red under such a wrong fix.
//
// The callee returns 1, so the 200 iterations print "200".
const char* kAnnotatedTwinLoop200 =
    "module M;\n"
    "import System;\n"
    "public class G\n"
    "  public static method F<T>(f: (T) -> string): int\n"
    "    return 1;\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var total: int := 0;\n"
    "    for var i in 0..<200 do\n"
    "      total := total + G.F(lambda(v: int) => v.ToString());\n"
    "    end for;\n"
    "    Console.WriteLine(total.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The whole diagnostic text of every diagnostic in `r`, newline-joined.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The line of the diagnostic whose text contains `needle`.  `runAot` packs a
// genuine rejection's whole captured stderr into ONE Diagnostic at
// SourceLocation{0,0}, so the line is read back out of the message TEXT
// (the `<path>:<line>:<col>:` prefix the driver prints).
int diagnosticLineFor(const JitResult& r, const std::string& needle) {
    static const std::regex kLoc(R"(:(\d+):(\d+):)");
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::size_t start = 0;
        while (start <= d.message.size()) {
            const std::size_t nl = d.message.find('\n', start);
            const std::string text = d.message.substr(
                start, nl == std::string::npos ? std::string::npos : nl - start);
            if (text.find(needle) != std::string::npos) {
                std::smatch m;
                if (std::regex_search(text, m, kLoc))
                    return std::stoi(m[1].str());
                return 0;
            }
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
    }
    return 0;
}

// The §14.5 phase-2 diagnostic, in the fragments that pin the RULE:
//   * the lambda's own parameter is the one that cannot be typed;
//   * the callee's type parameter is named (phase 3's error "names the
//     parameter", and phase 2's report names the open one);
//   * the remedies are §14.5 phase 2's own ("annotate the lambda's
//     parameters or supply explicit type arguments").
void expectPhase2Failure(const JitResult& r, const std::string& paramName) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    const std::string head = "the parameter `" + paramName +
                             "` of this lambda cannot be typed";
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, head.c_str()));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the callee's type parameter `T` is still free at this "
           "argument's turn"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "annotate the lambda's parameter, or supply explicit type "
           "arguments"));
    // The program was REJECTED: it never ran, so it printed nothing and
    // leaked nothing.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ---------------------------------------------------------------------------
// Row 1 — THE ISSUE'S LITERAL REPRO.  §14.5 phase 2's closing sentence: the
// lambda's parameter position `(T)` is still open at its own turn, so
// inference fails and the call is a compile error — the diagnostic names the
// lambda's parameter (`v`), the open type parameter (`T`), and phase 2's own
// remedies.
//
// RED on the base: the program COMPILES CLEAN and RUNS (it prints `0`).
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_open_param_slot_10632,
           issue_repro_rejected_at_compile_time_14_5) {
    auto r = runAot(kIssueRepro);
    expectPhase2Failure(r, "v");
    // The diagnostic lands at the lambda's own parameter (line 10).
    BEZEL_EXPECT_EQ(diagnosticLineFor(r, "cannot be typed"), 10);
}

// ---------------------------------------------------------------------------
// Row 2 — the same repro with the call inside a 200-pass loop.  On the base
// the program compiles and prints 200 lines; with the fix it is rejected
// before the loop runs, so NOTHING is printed.
//
// RED on the base: the program COMPILES CLEAN and RUNS.
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_open_param_slot_10632,
           issue_repro_200_pass_loop_rejected_before_it_runs_14_5) {
    auto r = runAot(kIssueReproLoop200);
    expectPhase2Failure(r, "v");
}

// ---------------------------------------------------------------------------
// Row 3 — the same shape with a TWO-PARAMETER formal (`(T, int) -> string`).
// The open position is the first slot; the call is rejected the same way.
//
// RED on the base: the program COMPILES CLEAN and RUNS.
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_open_param_slot_10632,
           a_two_parameter_formal_is_rejected_the_same_way_14_5) {
    auto r = runAot(kTwoParamFormal);
    expectPhase2Failure(r, "v");
}

// ---------------------------------------------------------------------------
// Row 4 — THE BOUNDARY CONTROL: the admitting twin.  The same call with the
// lambda's parameter ANNOTATED compiles, runs 200 iterations, prints the
// accumulated total, and leaks nothing.
//
// It is RED under a plausible wrong fix — one that rejects every lambda
// whose formal mentions a type parameter (the over-rejection this fix must
// not commit), or one that ignores the annotation and leaves the lambda
// untyped (then `v.ToString()` does not type-check against `int`).
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_open_param_slot_10632,
           the_annotated_twin_compiles_runs_and_leaks_nothing_14_5) {
    auto r = runAotChecked(kAnnotatedTwinLoop200);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// Row 5 — the SAME call with a NAMED argument (`f := lambda(v) => …`).
// §22.5 binds a named argument to its parameter, so the open position is
// the same one and the call is rejected the same way.
//
// The named call's own remedy — "or write the argument that binds `T`
// first" — is NOT given here: NO argument binds `T` in this shape, so the
// advice would name an argument that does not exist.  (#10073's shape, where
// a LATER lambda does bind the name, keeps the advice.)
//
// RED on the base: the program COMPILES CLEAN and RUNS.
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_open_param_slot_10632,
           the_named_spelling_is_rejected_the_same_way_14_5) {
    auto r = runAot(kNamedCall);
    expectPhase2Failure(r, "v");
    BEZEL_EXPECT_FALSE(bezel::test::diagnosticMessageContains(
        r, "or write the argument that binds"));
}

// ---------------------------------------------------------------------------
// Row 6 — the COLLECTION LITERAL shape: the element argument is a literal, so
// it binds nothing (§14.5 phase 1), and the lambda's parameter position `(T)`
// is still open at its own turn ⇒ §14.5 phase 2's closing sentence fires.
//
// This is the shape of the two rule-corpus cases `s14_5_5301` and
// `s14_5_5303`, whose banked `run` expectation contradicted their own cited
// rule (a collection literal "contributes no binding", so `T` is unbound and
// the call must be rejected); this change re-banks them `reject`.
//
// RED on the base: the program COMPILES CLEAN and RUNS.
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_open_param_slot_10632,
           a_collection_literal_element_argument_binds_nothing_14_5) {
    auto r = runAot(kCollectionLiteralElement);
    expectPhase2Failure(r, "v");
}

// ---------------------------------------------------------------------------
// Row 7 — the suite's SECOND base-green control, and the guard against the
// OVER-REJECTION: the LATER lambda's ANNOTATED parameter type binds `T`.
//
// §14.5 phase 1: "a lambda's annotated parameter types" are self-determined;
// §14.5's phase order completes phase 1 over ALL the arguments BEFORE phase 2
// starts — so `T := int` is established before the EARLIER lambda's turn and
// its parameter position `(T)` is CLOSED there.  The call is ADMITTED, and the
// earlier lambda's body (`a.ToString()`) type-checks only if the position was
// really closed by that binding.
//
// It is RED under a fix that decides "the parameter is unbound" from the
// phase-2 pass's own PARTIAL binding map (which skipped later lambda
// arguments wholesale, and so missed their phase-1 annotation binding).
// ---------------------------------------------------------------------------
BEZEL_TEST(lambda_open_param_slot_10632,
           a_later_annotated_lambda_binds_the_parameter_14_5) {
    auto r = runAotChecked(kLaterAnnotatedLambda);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ok\n");
    assertNoLeak(r);
}
