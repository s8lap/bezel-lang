// fix #9530 (§28.3 K8.2 / K8.1 / §28.9, v0.360): a value-shaped
// TEMPORARY — a `record` or a copyable `choice` CONSTRUCTION — produced while
// a CONDITION or a PATTERN GUARD is evaluated never released its
// runtime-managed payload.
//
// THE DEFECT (issue #9530, SHAPE 1 — the CONDITION position). A `record` or a
// copyable `choice` is a VALUE with no disposer of its own (§9.7), but its
// `string` component is a RUNTIME-MANAGED reference (§28.9) and the
// construction site's store is a BARE store — the value ALIASES the +1 the
// argument producer minted, so the +1 is the VALUE's to discharge.
//
// §28.3 K8 (v0.360) makes "each EVALUATION of a condition or guard" an
// enumerated FULL-EXPRESSION position, and K8.1 disposes an unbound temporary
// "at their full expression's end, after their uses, in reverse production
// order"; K8.2 adds "Conditions and guards are per-evaluation boundaries:
// temporaries never accumulate across iterations". So a value-shaped temporary
// produced in a condition is released at the END of that condition's
// evaluation.
//
// Nothing did. The condition's lowering registered no full-expression
// discharge for a value-shaped temporary, so the construction's +1 string
// payload leaked once per evaluation.
//
// MEASURED on this fix's base (r30-c1 @ d31be3957), 200 iterations under
// LeakSanitizer, `bezelc --sanitize=address`:
//
//   `if Shape.Named("p" + (i + 1000).ToString()).Size() > 0 then`
//       → "7600 byte(s) leaked in 400 allocation(s)";
//   the `while` CONDITION spelling of the same shape → the same;
//   the `elif` CONDITION spelling of the same shape → the same;
//   the PATTERN-GUARD spelling of the same shape → the same;
//
// and the programs' own output was correct ("200") throughout.
//
// THE FIX. The CONDITION / GUARD positions now register the discharge the
// DISCARD positions already had (#9517): the temporary's runtime-managed
// payload is released at the end of the evaluation, by the SAME walkers the
// BOUND positions use (`emitRecordStringFieldReleases` /
// `emitChoiceStringFieldReleases`).
//
// THE GATE is #9517's classifier, verbatim (`classifyFreshValueShapedTemp`,
// renamed from `classifyDiscardedValueShapedTemp` — the SAME predicate, not a
// fork of it), so the two positions cannot disagree about which construction
// owns its payload. A BORROW argument (a local, a parameter, a field read)
// fails that proof — the construction ALIASES the source's string and no
// retain is taken at the receiver position — so the SOURCE keeps the
// reference and the temporary must not release it: a DOUBLE FREE.
//
// ORACLE. `runAotChecked` — the checked AOT path: the program is compiled,
// linked with the generated-code AddressSanitizer, run, and LeakSanitizer
// checks the exit. Every row asserts the program's own output and exit value
// as well as the leak count, so a silent zero-fill cannot pass, and the rows
// LOOP 200 times (the issue's own measurement) so a per-evaluation leak
// cannot hide under the sanitizer's noise. The sanitizer leg is NOT skipped:
// the rows assert `checkedToolchainSkipped` is false, so a box without clang
// fails the row instead of passing it vacuously.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

// The CHOICE whose construction carries the payload: a copyable (value-like)
// `choice` with a `string` case payload. The construction site's store is a
// BARE store, so the constructed value ALIASES the +1 the argument producer
// minted (§28.9) — that +1 is the VALUE's to discharge.
const char* kShapeDecl =
    "module M; "
    "import System; "
    "public choice Shape Circle(r: int), Named(n: string); "
    "  public method Size(): int => (case this of "
    "Named(n) => n.Length, Circle(r) => r); "
    "end Shape; ";

// The issue's own repro, in the position under test. `body` is the
// statement(s) that make the evaluation happen 200 times.
std::string program(const char* body) {
    return std::string(kShapeDecl) +
           "public class Program "
           "  public static method Main() "
           "    var i := 0; "
           "    var total := 0; "
           "    while i < 200 do\n      " +
           body +
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(total); "
           "  end Main; "
           "end Program; ";
}

// The `if` POSITION: the condition of an `if` statement.
const char* kIfBody =
    "if Shape.Named(\"p\" + (i + 1000).ToString()).Size() > 0 then\n"
    "        total := total + 1;\n"
    "      end;\n";

// The `elif` POSITION: the second test of an `if` / `elif` chain. The first
// test is false, so the `elif` condition is the one that evaluates the
// temporary.
const char* kElifBody =
    "if total < 0 then\n"
    "        total := total + 1;\n"
    "      elif Shape.Named(\"p\" + (i + 1000).ToString()).Size() > 0 then\n"
    "        total := total + 1;\n"
    "      else\n"
    "        total := total + 1;\n"
    "      end;\n";

// The PATTERN-GUARD POSITION: a `case` arm's `when` guard. §19.4's guard is
// a guard evaluation, so §28.3 K8.2 makes it its own boundary too.
std::string patternGuardProgram() {
    return std::string(kShapeDecl) +
           "public class Program "
           "  public static method Main() "
           "    var i := 0; "
           "    var total := 0; "
           "    while i < 200 do "
           "      var s := Shape.Circle(i); "
           "      var r := (case s of "
           "        Shape.Circle(v) when "
           "          Shape.Named(\"p\" + (i + 1000).ToString()).Size() > 0 => 1, "
           "        _ => 0); "
           "      total := total + r; "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(total); "
           "  end Main; "
           "end Program; ";
}

// The BORROWED-SOURCE CONTROL: the construction's argument is a BORROW — a
// FIELD READ of a live object — so the constructed value ALIASES the field's
// string and the FIELD owns that reference (§35.3 / #4254's bare store; the
// same model #5855's bound twin uses). The temporary must NOT be released:
// doing so would free a string the field still owns — a DOUBLE FREE, and the
// later read of the field a use-after-free.
//
// This row is GREEN on the base (there was nothing to release) and is the
// control for the fix's gate: it is RED under the PLAUSIBLE WRONG FIX that
// releases every value-shaped temporary produced in a condition (the
// over-broad reading of "release the condition's temporary"), which frees the
// field's string and leaves `h.V` dangling. The `assertNoLeak` over 200
// iterations is a check a conformance-corpus case cannot express (the corpus
// checks stdout, not the sanitizer's verdict), so it is admitted here.
std::string borrowedSourceProgram() {
    return std::string(kShapeDecl) +
           "public class Holder "
           "  public V: string := \"p\" + (1000).ToString(); "
           "end Holder; "
           "public class Program "
           "  public static method Main() "
           "    var h := new Holder(); "
           "    var i := 0; "
           "    var total := 0; "
           "    while i < 200 do "
           "      if Shape.Named(h.V).Size() > 0 then "
           "        total := total + 1; "
           "      end; "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(total); "
           "    Console.WriteLine(h.V.Length); "
           "  end Main; "
           "end Program; ";
}

// fix-forward #9530 — the SHORT-CIRCUIT row.
//
// THE DEFECT the non-author review found in 8ec718b5b (r43-rev-m227-9530):
// the captured receiver slot is a BARE `entryAlloca` — never initialised —
// and the K8.2 discharge runs at the END of the WHOLE condition, which for
// `flag and <temporary>` is the merge block BOTH edges reach. On the
// short-circuit edge the right operand was never evaluated, so its slot was
// never stored, and the discharge read an UNINITIALISED slot and released a
// garbage string pointer.
//
// MEASURED on 8ec718b5b: the program aborted with "bezel: fatal: refcount
// over-release (string) — two releases for one reference; terminating per
// §28.9" (3 of 3 runs) where the base printed 190 and exited 0.
//
// The row exercises the FIRST evaluation short-circuiting over a DIRTIED
// stack: `Dirty` leaves a `Named` choice (and its payload) on the stack, so
// the uninitialised slot holds a plausible-looking string pointer — the
// shape that turned the read into a double free.
//
// §28.3 K8.1 (v0.360): "a temporary whose producing subexpression never ran
// was never produced" — so the skipped edge must discharge NOTHING.
std::string shortCircuitProgram(bool secondDirtyHelper) {
    std::string dirty =
        "  public static method Dirty(k: int, flag: bool): int "
        "    var total := 0; "
        "    var x1 := k + 1; ";
    if (secondDirtyHelper)
        dirty += "    var x2 := k + 2; ";
    dirty +=
        "    var c := Shape.Named(\"zz\" + k.ToString()); "
        "    total := total + c.Size(); "
        "    return total; "
        "  end Dirty; ";
    return std::string(kShapeDecl) +
           "public class Program " +
           dirty +
           "  public static method Probe(k: int, flag: bool): int "
           "    var total := 0; "
           "    if flag and Shape.Named(\"p\" + k.ToString()).Size() > 0 then "
           "      total := total + 1; "
           "    end; "
           "    return total; "
           "  end Probe; "
           "  public static method Main() "
           "    var t := 0; "
           "    var i := 0; "
           "    while i < 100 do "
           "      t := t + Dirty(i, false); "
           "      t := t + Probe(i, false); "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(t); "
           "  end Main; "
           "end Program; ";
}

// fix-forward #9530 — the NESTED-BOUNDARY row.
//
// THE DEFECT the non-author review found in 8ec718b5b: `condBoundaryTemps_`
// was ONE flat vector, so a NESTED boundary (a pattern guard evaluated as an
// ARGUMENT of the outer condition's own call) discharged EVERY temporary the
// outer boundary had captured — including the outer call's RECEIVER, whose
// callee had not run yet. The outer call then read a released payload.
//
// MEASURED on 8ec718b5b (ASan): "AddressSanitizer: SEGV on unknown address
// 0x8 ... in bz$M.Shape$Size" (a use after release), where the base printed
// 200 and exited 0 (with only the pre-existing leak).
//
// §28.3 K8.1 (v0.360): a temporary is disposed "after their uses" — the outer
// receiver's use is the outer call, which the inner boundary must not
// precede.
std::string nestedGuardProgram() {
    return std::string(
               "module M; "
               "import System; "
               "public choice Shape Circle(r: int), Named(n: string); "
               "  public method Size(): int => (case this of "
               "Named(n) => n.Length, Circle(r) => r); "
               "  public method Plus(x: int): int => Size() + x; "
               "end Shape; ") +
           "public class Program "
           "  public static method Main() "
           "    var t := 0; "
           "    var i := 0; "
           "    while i < 200 do "
           "      var s := Shape.Circle(i); "
           "      if Shape.Named(\"p\" + (i + 1000).ToString()).Plus((case s of "
           "          Shape.Circle(v) when "
           "            Shape.Named(\"q\" + (i + 1000).ToString()).Size() > 0 => 1, "
           "          _ => 0)) > 4 then "
           "        t := t + 1; "
           "      end; "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(t); "
           "  end Main; "
           "end Program; ";
}

// fix-forward #9530 (second) — the ON-DEMAND BODY rows.
//
// THE DEFECT the second non-author review found in ad7b50480: the boundary
// state was CODEGEN-GLOBAL (a depth counter plus one vector of raw slots).
// Lowering a condition can lower ANOTHER function's body on demand — a lambda
// literal written in the condition, or the first instantiation of a generic
// method called there — and that body's value-form receiver spill (an alloca
// of THAT function) was captured into the OUTER boundary, whose discharge
// then referenced it from the outer function:
//   "Referring to an instruction in another function!" →
//   "bezelc: codegen error: IR verification failed (malformed IR emitted)".
// Both programs are valid and compile and run on the base.
//
// §28.3 K8 (v0.360): a full expression's temporaries are disposed "at their
// full expression's end" — the condition's boundary owns the temporaries of
// THAT evaluation, not those of a different function body. The rows assert,
// on the PLAIN AOT path, that the program compiles and runs with the right
// output and no over-release. They take no checked (LeakSanitizer) leg: the
// lambda / generic body's own receiver temporary sits in a NON-condition
// position, which still leaks on the base and here alike (#9546, a separate
// open shape), so the checked leg would report that leak, not this defect.
std::string onDemandBodyProgram(const char* members, const char* cond) {
    return std::string(kShapeDecl) +
           "public class Program " +
           std::string(members) +
           "  public static method Main() "
           "    var i := 0; "
           "    var t := 0; "
           "    while i < 200 do "
           "      if " + cond + " then t := t + 1; end; "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(t); "
           "  end Main; "
           "end Program; ";
}

// A LAMBDA literal in the condition, whose body has a value-form receiver
// temporary (the reviewer's `lam_min.bzl`, looped 200 times).
std::string lambdaInConditionProgram() {
    return onDemandBodyProgram(
        "  public static method Apply(f: (int) -> int, k: int): int => f(k); ",
        "Apply(lambda(k: int) => "
        "Shape.Named(\"p\" + k.ToString()).Size(), i + 1000) > 0");
}

// The FIRST instantiation of a GENERIC method called in the condition, whose
// body has a value-form receiver temporary (the reviewer's `gen_min.bzl`,
// looped 200 times).
std::string genericInConditionProgram() {
    return onDemandBodyProgram(
        "  public static method G<T>(x: T): int "
        "    var n := Shape.Named(\"g\" + (1).ToString()).Size(); "
        "    return n; "
        "  end G; ",
        "G<int>(i) > 0");
}

// fix-forward #9530 (second) — the RECORD-shaped temporary in a condition.
// The earlier rows cover the CHOICE spelling only. A POSITIONAL record (no
// explicit constructor) is the record construction #9517's classifier
// PROVES owns its payload, so it is the record shape this fix discharges. A
// record with an EXPLICIT constructor is NOT: the classifier treats the
// constructor body as opaque (it may alias or retain the argument), so that
// temporary still leaks in a condition exactly as it does at a discard —
// the bounded direction, never a wrong release.
std::string positionalRecordConditionProgram() {
    return std::string(
               "module M; "
               "import System; "
               "public record P(Name: string) "
               "  public method Len(): int => Name.Length; "
               "end P; ") +
           "public class Program "
           "  public static method Main() "
           "    var t := 0; "
           "    var i := 0; "
           "    while i < 200 do "
           "      if (new P(\"p\" + (i + 1000).ToString())).Len() > 0 then "
           "        t := t + 1; "
           "      end; "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(t); "
           "  end Main; "
           "end Program; ";
}

// fix-forward #9530 (second) — a LAMBDA in the condition whose body has a
// condition OF ITS OWN. Two boundaries in two functions: the OUTER
// condition's receiver temporary (captured before the lambda body lowers)
// and the lambda's own `if` condition's receiver temporary (a boundary
// opened IN the lambda, discharged there). A guard that merely switches the
// capture OFF while another function body lowers would leak the inner one;
// a guard that does not separate the functions would fail IR verification.
std::string lambdaWithOwnConditionProgram() {
    return std::string(kShapeDecl) +
           "public class Program "
           "  public static method Apply(f: (int) -> int, k: int): int => f(k); "
           "  public static method Main() "
           "    var t := 0; "
           "    var i := 0; "
           "    while i < 200 do "
           "      if Shape.Named(\"o\" + (i + 1000).ToString()).Size() + "
           "         Apply(lambda(k: int) => do "
           "           var r := 0; "
           "           if Shape.Named(\"p\" + k.ToString()).Size() > 0 then "
           "             r := 1; "
           "           end; "
           "           return r; "
           "         end, i + 1000) > 0 then "
           "        t := t + 1; "
           "      end; "
           "      i := i + 1; "
           "    end; "
           "    Console.WriteLine(t); "
           "  end Main; "
           "end Program; ";
}

}  // namespace

// THE REGRESSION ROW: the issue's own repro — the CONDITION of an `if`
// statement. RED on the base (7600 B / 400 allocations over 200 iterations),
// GREEN with the fix.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           if_condition_value_shaped_temp_released) {
    auto r = runAotChecked(program(kIfBody));
    expectClean(r, 0, std::string("200\n"));
}

// The `while` CONDITION: the same shape in the position in which the leak
// ACCUMULATED across iterations (the condition is re-evaluated every
// iteration). RED on the base (the same 7600 B / 400 allocations), GREEN
// with the fix.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           while_condition_value_shaped_temp_released) {
    auto r = runAotChecked(
        "module M; "
        "import System; "
        "public choice Shape Circle(r: int), Named(n: string); "
        "  public method Size(): int => (case this of "
        "Named(n) => n.Length, Circle(r) => r); "
        "end Shape; "
        "public class Program "
        "  public static method Main() "
        "    var i := 0; "
        "    var total := 0; "
        "    while i < 200 and "
        "      Shape.Named(\"p\" + (i + 1000).ToString()).Size() > 0 do "
        "      total := total + 1; "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "  end Main; "
        "end Program; ");
    expectClean(r, 0, std::string("200\n"));
}

// The `elif` CONDITION: the second test of an `if` / `elif` chain — its own
// evaluation, its own boundary. RED on the base (the same 7600 B / 400
// allocations), GREEN with the fix.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           elif_condition_value_shaped_temp_released) {
    auto r = runAotChecked(program(kElifBody));
    expectClean(r, 0, std::string("200\n"));
}

// The PATTERN GUARD: a `case` arm's `when` guard is a guard evaluation, so
// §28.3 K8.2 makes it its own boundary too. RED on the base (the same
// 7600 B / 400 allocations), GREEN with the fix.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           pattern_guard_value_shaped_temp_released) {
    auto r = runAotChecked(patternGuardProgram());
    expectClean(r, 0, std::string("200\n"));
}

// THE BOUNDARY CONTROL: the BORROWED source's payload is NOT released. See
// the comment above the program for why this row is the control for the
// gate, and what a plausible wrong fix would do to it.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           borrowed_source_payload_not_released) {
    auto r = runAotChecked(borrowedSourceProgram());
    expectClean(r, 0, std::string("200\n5\n"));
}

// fix-forward #9530 — the SHORT-CIRCUIT row. RED on 8ec718b5b (the program
// ABORTED with "refcount over-release (string)"), GREEN with the fix-forward.
//
// BOTH ORACLES: the PLAIN AOT path is the one that catches the over-release
// (the runtime's own §28.9 over-release check aborts the program — it fires
// in a plain build, where the stale stack bytes are still there), and the
// CHECKED path (ASan + LSan) catches the use-after-free and the leak.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           short_circuit_skipped_operand_no_over_release) {
    const std::string source = shortCircuitProgram(/*secondDirtyHelper=*/false);
    auto plain = runAot(source);
    didNotCrash(plain, 0, std::string("390\n"));
    auto checked = runAotChecked(source);
    expectClean(checked, 0, std::string("390\n"));
}

// fix-forward #9530 — the SECOND short-circuit row, with a DIFFERENT dirty
// stack (two locals in the helper), so the row does not depend on one
// particular stale-slot layout. RED on 8ec718b5b, GREEN with the fix-forward.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           short_circuit_skipped_operand_no_over_release_dirty) {
    const std::string source = shortCircuitProgram(/*secondDirtyHelper=*/true);
    auto plain = runAot(source);
    didNotCrash(plain, 0, std::string("390\n"));
    auto checked = runAotChecked(source);
    expectClean(checked, 0, std::string("390\n"));
}

// fix-forward #9530 — the NESTED-BOUNDARY row: a pattern guard evaluated as
// an ARGUMENT of the outer condition's own call. RED on 8ec718b5b (the
// program SEGV'd in `bz$M.Shape$Size` on a use after release), GREEN with the
// fix-forward.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           nested_guard_outer_receiver_not_released_early) {
    const std::string source = nestedGuardProgram();
    auto plain = runAot(source);
    didNotCrash(plain, 0, std::string("200\n"));
    auto checked = runAotChecked(source);
    expectClean(checked, 0, std::string("200\n"));
}

// fix-forward #9530 (second) — a LAMBDA in the condition. RED on ad7b50480
// (the compile FAILED: "Referring to an instruction in another function!",
// IR verification failed), GREEN with the fix-forward.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           lambda_body_in_condition_not_captured_by_outer_boundary) {
    auto plain = runAot(lambdaInConditionProgram());
    didNotCrash(plain, 0, std::string("200\n"));
}

// fix-forward #9530 (second) — a GENERIC method's first instantiation in the
// condition. RED on ad7b50480 (the same IR-verification compile failure),
// GREEN with the fix-forward.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           generic_body_in_condition_not_captured_by_outer_boundary) {
    auto plain = runAot(genericInConditionProgram());
    didNotCrash(plain, 0, std::string("200\n"));
}

// fix-forward #9530 (second) — a POSITIONAL RECORD temporary in a condition.
// RED on a compiler WITHOUT #9530 (MEASURED with the r30-c1 staging bezelc
// built before #9530: "7600 byte(s) leaked in 400 allocation(s)" over 200
// iterations), GREEN with the series.
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           if_condition_positional_record_temp_released) {
    auto r = runAotChecked(positionalRecordConditionProgram());
    expectClean(r, 0, std::string("200\n"));
}

// fix-forward #9530 (second) — the OUTER condition and the lambda's OWN
// condition each discharge their temporary in their own function. RED on a
// compiler WITHOUT #9530 (MEASURED with the r30-c1 staging bezelc built
// before #9530: "15200 byte(s) leaked in 800 allocation(s)" over 200
// iterations), GREEN with the fix-forward. (Green on ad7b50480 too: it is the
// control that a guard which merely switches the capture OFF while another
// body lowers would turn RED.)
BEZEL_TEST(ownership_value_shaped_temp_condition_release_9530,
           lambda_body_own_condition_discharges_in_its_own_function) {
    const std::string source = lambdaWithOwnConditionProgram();
    auto plain = runAot(source);
    didNotCrash(plain, 0, std::string("200\n"));
    auto checked = runAotChecked(source);
    expectClean(checked, 0, std::string("200\n"));
}
