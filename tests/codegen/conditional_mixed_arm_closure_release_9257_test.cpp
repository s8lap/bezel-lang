// Regression tests for issue #9257 — a CONDITIONAL whose arms MIX a +1
// closure PRODUCER with a BORROW (a function-typed local) or a `null` literal
// leaked the producer arm's 64 B closure cell on the producer path.
//
// THE DEFECT.
//
// §27.6 (v0.359) forms a method reference as a FUNCTION VALUE, and §28.9
// (v0.359) puts a function value's backing object under the runtime's
// lifetime, verbatim:
//
//   "Runtime management governs the *function value itself* — the
//    heap-allocated closure object that backs it — and relaxes nothing about
//    the values the closure captures"
//
// so the cell a method reference forms is a +1 the CONSUMER must discharge
// exactly once.
//
// A conditional `(if c then X else Y)` runs only the runtime-selected arm, so
// its MERGE carries the producer arm's fresh +1 on the producer path. When the
// other arm is a BORROW (a function-typed local) or a `null` literal, the merge
// was PATH-DEPENDENT: +1 on the producer path, +0 (or null) on the borrow
// path. No consumer could discharge a path-dependent reference, so the shared
// producer gate `Emitter::isPlusOneClosureProducer`
// (src/codegen/LlvmBackend_Setup.cpp) answered FALSE for the mixed shape
// (deliberately — #9170's own note says so) and NOBODY dropped the producer's
// cell: it leaked 64 B per producer path.
//
// MEASURED on the base (r30-c1 @ 4a5bb8e35) with `bezelc --sanitize=address`,
// the issue's own repros over 200 iterations:
//
//   shape 1 (a method-group arm and a `null` arm): stdout `500` (correct)
//     "SUMMARY: AddressSanitizer: 6400 byte(s) leaked in 100 allocation(s)."
//   shape 2 (a method-group arm and a function-typed-local arm): stdout
//     `17600` (correct)
//     "SUMMARY: AddressSanitizer: 12864 byte(s) leaked in 201 allocation(s)."
//     — 200 producer cells (one per producer path) plus the ONE cell of the
//     borrow local itself, which is the SEPARATE #8432 defect ("a closure
//     local handed to an eager LINQ terminal … is never released").
//
// THE FIX — PER-PATH MINTING, NOT A GATE EXTENSION.
//
// A gate that answered "producer" for the mixed shape would OVER-RELEASE on
// the borrow path (it would discharge a cell it does not own). So the merge is
// NORMALIZED FIRST, exactly as `lowerConditional` already normalizes every
// arm of a `string` result to +1 (the #1948 / #2200 per-arm mint: a producer
// arm transfers its reference, a borrow arm is RETAINED in its own block):
//
//   * the producer arm keeps its fresh +1;
//   * the borrow arm is RETAINED (`bz_closure_retain`, null-safe) in ITS OWN
//     block, so it carries the merge's own +1 and the SOURCE's reference is
//     untouched;
//   * a `null` arm's retain is a no-op (null-safe), so the merge is
//     "null or +1" — a shape every discharge (`bz_closure_release`) handles;
//   * a diverging `throw` arm produces no value at all, so the merge is the
//     producer arm's +1 on every path.
//
// BOTH PATHS THEN YIELD THE SAME OWNERSHIP, and the producer side
// (`isPlusOneClosureProducer`'s conditional arm) and the mint side
// (`lowerConditional`) ask the SAME question
// (`Emitter::isMixedArmClosureConditional`), so the two halves of the protocol
// cannot drift apart.
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row asserts
// the program's own output AND that LeakSanitizer counted nothing, so a
// silent zero-fill cannot pass and no double free can hide. `runAot` CANNOT be
// the oracle here: it does not run the AddressSanitizer pass over the
// generated module (only `runAotChecked` sets `opts.sanitizeAddress`), so the
// leak would go unreported and every row would be green on the base — pinning
// nothing. This is the same reason the neighbouring #9170 row (tests/
// ownership/conditional_method_group_closure_release_9170_test.cpp) uses the
// checked oracle, and lane-contract §5 requires it for disposal/ownership
// work. The rows LOOP (200 iterations inside the program), so the leak cannot
// hide under the sanitizer's noise.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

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

// The strict oracle: the program ran (a toolchain SKIP fails the row instead
// of passing it silently), it printed the expected text and exited normally,
// LeakSanitizer counted NOTHING, and no AddressSanitizer report of any kind
// is present (a double free would land there).
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

// ROW 1 — the issue's LITERAL repro, shape 1: a method-group arm and a
// `null` arm, bound to a NULLABLE function-typed local. 100 of the 200
// iterations take the producer path, so the base leaks 100 x 64 B; the total
// is 100 x P(5) = 500.
//
// RED on the base: 6400 B leaked in 100 allocations. GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           issue_repro_method_group_arm_with_null_arm_is_released) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var f: ((int) -> int)? := (if i mod 2 = 0 then P else null); "
        "      if f <> null then t := t + f(5); end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "500\n");
}

// ROW 2 — the mixed shape with a FUNCTION-TYPED LOCAL as the borrow arm, the
// issue's second named shape. The borrow local `g` is bound from the
// method's function-typed PARAMETER `f`, so `g` is an ordinary alias whose
// own scope-end release is armed (the issue's own spelling — a borrow local
// handed to an EAGER TERMINAL — additionally carries the SEPARATE #8432
// defect, the local's own cell, and is therefore not used here).
//
// The conditional's value is bound to a local `h`, so the DISCHARGE is the
// local's scope-end `bz_closure_release` — the second consumer of the shared
// producer gate (the first is the eager operator's call-site release).
// `Q(3) = 3` and `f(3) = P(3) = 3`, so the total is 200 x 3 = 600.
//
// RED on the base: 12800 B leaked in 200 allocations (one 64 B cell per
// producer path). GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           method_group_arm_with_closure_local_arm_is_released) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i; "
        "  static method Mix(f: (int) -> int, c: bool): int "
        "    var g := f; "
        "    var h := (if c then Q else g); "
        "    return h(3); "
        "  end Mix; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      t := t + Mix(P, i mod 2 = 0); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "600\n");
}

// ROW 3 — the mixed shape discharged by the EAGER OPERATOR's call-site
// release. stdlib §5 (v0.359) makes the eager operators CALL-BOUNDED — "they
// invoke the callback during the call and retain nothing" — so the CALL SITE
// solely owns the merge's +1 and must release it when the call returns. The
// array is [5, 6], so `Sum` is 11 on either arm (`Q(5) + Q(6) = 11` and
// `f(5) + f(6) = P(5) + P(6) = 11`), and the total is 200 x 11 = 2200.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           method_group_arm_with_borrow_arm_in_eager_selector_is_released) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i; "
        "  static method Mix(f: (int) -> int, a: Array<int>, c: bool): int "
        "    return a.Sum((if c then Q else f)); "
        "  end Mix; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<int>(); "
        "      a.Add(5); a.Add(6); "
        "      t := t + Mix(P, a, i mod 2 = 0); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "2200\n");
}

// ROW 4 — the mixed shape discharged by a USER METHOD's call-bounded
// function-typed formal. §28.14 (v0.359): "A function-typed parameter
// *without* `scoped` is **call-bounded**: the callee may invoke the callback
// during the call but may not retain it past the call" — so the CALL SITE
// owns the +1 and must discharge it after the call. This is the general call
// path's `producerArg` (src/codegen/LlvmBackend_Calls2.cpp), a THIRD consumer
// of the shared producer gate.
//
// `P(7) = 7` on either arm, so the total is 200 x 7 = 1400.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           method_group_arm_with_borrow_arm_in_call_bounded_formal_is_released) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i; "
        "  static method Use(f: (int) -> int): int => f(7); "
        "  static method Run(f: (int) -> int, c: bool): int "
        "    return Use((if c then P else f)); "
        "  end Run; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      t := t + Run(P, i mod 2 = 0); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "1400\n");
}

// CONTROL 1 — the BOTH-PRODUCERS twin of ROW 3, the shape the issue records
// as already correct (#9170: "a conditional of two method groups — clean").
// It must STAY correct: the per-arm retain must not turn the both-producers
// merge into a double reference.
//
// GREEN on the base and with the fix. RED under a plausible wrong fix — one
// that retains BOTH arms of a both-producers merge, or that discharges the
// merge twice: the cell would be freed twice and AddressSanitizer would
// report a double free.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           both_producer_arms_conditional_twin_stays_clean) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i * 3; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var a := new Array<int>(); "
        "      a.Add(5); a.Add(6); "
        "      t := t + a.Sum((if i mod 2 = 0 then P else Q)); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "4400\n");
}

// CONTROL 2 — the SINGLE-METHOD-GROUP-IN-A-NULLABLE-LOCAL control the issue
// names ("a SINGLE method group in a nullable local — `var f: ((int) -> int)?
// := P;` — clean (1000, no leak)"). It must STAY clean: the fix's per-arm
// mint must not add a reference to a merge that is already a plain +1.
//
// GREEN on the base and with the fix. RED under a plausible wrong fix — one
// that retains the producer arm as well (the merge would carry +2 and the
// single scope-end release would drop one of them): LeakSanitizer would
// report 64 B leaked per iteration.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           single_method_group_in_nullable_local_twin_stays_clean) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var f: ((int) -> int)? := P; "
        "      if f <> null then t := t + f(5); end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "1000\n");
}

// ---------------------------------------------------------------------------
// FIX-FORWARD (review r43-rev-m136-9257, finding F1). The per-arm retain makes
// the mixed merge own one reference on EVERY path, so every consumer of the
// merge must give that reference back. The consumers above all ask
// `isPlusOneClosureProducer`; the three below did not, so on the fix's first
// cut the BORROW path's retain was never released (a borrow-only run that was
// clean on the base leaked `g`'s 64 B cell) and every PRODUCER path leaked
// `P`'s fresh cell exactly as on the base. They now release the merge once
// used (`Emitter::isMixedArmClosureConditionalOperand`).
//
// Each row alternates the two paths (100 producer, 100 borrow iterations), so
// it is RED both on the base (100 producer cells, the pre-existing leak) and
// on the first cut (those 100 plus the never-released borrow retain), and
// GREEN only when both paths are discharged.
// ---------------------------------------------------------------------------

// ROW 5 — F1's DIRECT INVOCATION `(if c then P else g)(5)` (review probes
// s03 / q01 / u07). The callee is neither a symbol nor a call, so the call
// reaches the closure-valued-expression arm of `lowerCall`, which released
// only a chain-call result. 100 x P(5) + 100 x g(5) = 500 + 3500 = 4000.
//
// RED on the base: 100 allocations leaked (P's cell on each producer path).
// RED on the first cut (3b610efbe): 101 (plus `g`'s retained cell). GREEN with
// the fix-forward.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           direct_invocation_of_mixed_conditional_releases_the_merge) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    var g := lambda(x: int) => x * 7; "
        "    for var i in 0 ..< 200 do "
        "      t := t + (if i mod 2 = 0 then P else g)(5); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "4000\n");
}

// ROW 6 — F1's `=` COMPARISON of a mixed conditional with a function value
// (review probe u09). §27.7.1 routes `=` on two function-typed operands
// through `bz_closure_value_equals`; the comparison is the merge's last use.
// `g = g` holds on the 100 borrow iterations and `P = g` never does, so the
// count is 100.
//
// RED on the base: 100 allocations leaked. RED on the first cut: 101. GREEN
// with the fix-forward.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           equality_comparison_of_mixed_conditional_releases_the_merge) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    var g := lambda(x: int) => x * 7; "
        "    for var i in 0 ..< 200 do "
        "      if (if i mod 2 = 0 then P else g) = g then t := t + 1; end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "100\n");
}

// ROW 7 — the NULL-TEST twin of ROW 6: `(if c then P else null) <> null`.
// A null-literal operand is not a function-typed operand, so the comparison
// takes the plain pointer test (the `isPlusOneStringProducer` arm's closure
// twin now releases the merge); the merge is "null or P's +1", and
// `bz_closure_release` is null-safe. The 100 producer iterations count.
//
// RED on the base and on the first cut: 100 allocations leaked (P's cell on
// each producer path). GREEN with the fix-forward.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           null_test_of_mixed_conditional_releases_the_merge) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      if (if i mod 2 = 0 then P else null) <> null then t := t + 1; end if; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "100\n");
}

// ROW 8 — the review's NOTE: a borrow arm spelt with the null-forgiving `!`
// (`fq!`, a NULLABLE function-typed parameter). §17.12's `!` yields the
// operand's own pointer, so `fq!` is the same borrow as `fq` and the mixed
// shape is #9257's own; `isMixedArmClosureConditional` declined it on the
// first cut (the arm was not an identifier), so the merge stayed
// path-dependent and the producer path leaked exactly as on the base.
// 200 x 3 = 600.
//
// RED on the base and on the first cut: 100 allocations leaked (Q's cell on
// each producer path). GREEN with the fix-forward.
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           null_forgiving_borrow_arm_takes_the_per_arm_retain) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i; "
        "  static method Mix(fq: ((int) -> int)?, c: bool): int "
        "    var h := (if c then Q else fq!); "
        "    return h(3); "
        "  end Mix; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      t := t + Mix(P, i mod 2 = 0); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "600\n");
}

// ---------------------------------------------------------------------------
// FIX-FORWARD 2 (review r43-rev-c83-9257-ff, finding §5). A mixed conditional
// is itself a +1 producer, so a conditional with a mixed conditional as one
// arm and a producer as the other — `(if c then P else (if d then Q else g))`
// — is a BOTH-PRODUCER merge, not a "mixed" one. Its inner arm still retains
// `g` on the borrow path. The first fix-forward released the merge at the
// direct invocation, the `=` comparison and the null test only when the
// conditional was MIXED, so that retain was never given back: a borrow-only
// run, clean on the base, leaked one allocation per call. The release sites
// now ask the PRODUCER question (`Emitter::isPlusOneClosureConditionalOperand`
// asks `isPlusOneClosureProducer`).
//
// `g` is minted PER ITERATION, so each unreleased retain is one leaked
// allocation, and every row cycles through EVERY arm, so it is RED on the base
// (the producer paths' fresh cells, never released there) and on the first
// fix-forward 3ccb4cb39 (those plus the borrow path's retain), and GREEN only
// when every path is discharged. The deciding sentence is §28.9 (v0.359):
// "Runtime management governs the *function value itself* — the
// heap-allocated closure object that backs it".
// ---------------------------------------------------------------------------

// ROW 9 — the review's repro (harvest o05) with every path taken: a DIRECTLY
// invoked conditional whose else arm is a mixed conditional. i mod 3 picks
// P (67 x 5), Q (67 x 6) and g (66 x 35): 335 + 402 + 2310 = 3047.
//
// MEASURED (`bezelc --sanitize=address`, this program): the first
// fix-forward leaked 200 allocations (67 P cells + 67 Q cells + 66 retains of
// `g`).
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           direct_invocation_of_conditional_with_nested_mixed_arm_releases_the_merge) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i + 1; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + (if i mod 3 = 0 then P else (if i mod 3 = 1 then Q else g))(5); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "3047\n");
}

// ROW 10 — the DEPTH-3 twin of ROW 9: the innermost conditional is mixed, the
// middle one is a both-producer merge of `Q` and the innermost, and the outer
// one a both-producer merge of `P` and the middle. i mod 4 picks P, Q, R and
// g 50 times each: 50 x (5 + 6 + 7 + 35) = 2650.
//
// MEASURED: the first fix-forward leaked 200 allocations (150 producer cells
// + 50 retains of `g`).
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           direct_invocation_of_depth3_nested_mixed_conditional_releases_the_merge) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i + 1; "
        "  static method R(i: int): int => i + 2; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + (if i mod 4 = 0 then P else (if i mod 4 = 1 then Q "
        "               else (if i mod 4 = 2 then R else g)))(5); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "2650\n");
}

// ROW 11 — the NULLABLE twin of ROW 9, bound to a local: the inner mixed
// conditional's borrow arm is a NULLABLE parameter `fq`, so both conditionals
// are typed nullable and the outer both-producer merge fell under #4040's
// nullable gate in `isPlusOneClosureProducer` — the local's scope-end release
// never fired, and the inner arm's retain of `fq` leaked on the borrow path.
// The merge is "null or +1" on every path and `bz_closure_release` is
// null-safe, so a both-producer merge with a producer-CONDITIONAL arm is now
// a producer even when nullable. A fresh lambda is passed per call, so each
// unreleased retain keeps one cell alive. Output as ROW 9: 3047.
//
// MEASURED: the first fix-forward leaked 200 allocations (and its borrow-only
// twin, clean on the base, 200 too).
BEZEL_TEST(conditional_mixed_arm_closure_release_9257,
           nullable_local_bound_to_conditional_with_nested_mixed_arm_releases_the_merge) {
    const std::string src =
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i + 1; "
        "  static method Mix(fq: ((int) -> int)?, i: int): int "
        "    var f: ((int) -> int)? := "
        "      (if i mod 3 = 0 then P else (if i mod 3 = 1 then Q else fq)); "
        "    if f <> null then return f(5); end if; "
        "    return 0; "
        "  end Mix; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      t := t + Mix(lambda(x: int) => x * 7, i); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    expectClean(runAotChecked(src), 0, "3047\n");
}
