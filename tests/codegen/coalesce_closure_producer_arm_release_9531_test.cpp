// Regression tests for issue #9531 — a `??` join whose OPERAND is a +1
// PRODUCER (a method reference) leaked the producer's 64 B cell on the
// NORMAL path.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * §28.3.4 (v0.360) *Producers*, the `a ?? b` row: the result is "the
//     **meet** of the ownership states of `a` and `b`" per K7 — "owned ⊓
//     owned = **owned**, exactly one arm's value produced and discharged".
//   * §7.7 (v0.360) *Evaluation*: "the right operand is evaluated only when
//     the left operand's value is `null` — when the left is non-null the
//     right operand expression does not run at all, and none of its calls,
//     allocations, side effects, or faults occur … no operand's value is ever
//     produced and then discarded … The ownership meet above needs no rule
//     about unselected producers for that reason — an owned right operand
//     that is not selected was never produced."
//   * §28.9 (v0.360): a function-typed value is runtime-managed and
//     "Runtime management governs the *function value itself* — the
//     heap-allocated closure object that backs it" — so every reference to
//     that object is given back exactly once, by the holder that took it.
//   * §27.6 (v0.360): a method reference forms a function value, and the
//     cell it forms is a fresh production.
//
// THE DEFECT.
//
//     var r: ((int) -> int)? := P ?? G;
//
// `P` and `G` are method references, so each forms its own fresh closure cell
// (§27.6). The join takes the LEFT arm's cell — a producer's cell is never
// null, so the RIGHT arm never runs and its cell is never even formed
// (§7.7) — and the join's value therefore carries EXACTLY ONE reference, the
// producer's.
//
// But `isPlusOneClosureProducer` had no `??` arm: it admitted a lambda
// literal, a conditional of two producers (#4040 / #9170), a method reference
// (#9216) and a property reference (#4151), and NOT the join. So the
// binding that receives the join's result was never classified as holding a
// +1, its scope-end `bz_closure_release` was never armed, and the producer's
// cell was never given back.
//
// MEASURED on the base (`r30-c1` @ 577ecfcba), the issue's own repro over 200
// iterations (`bezelc --sanitize=address`, LeakSanitizer at exit):
//
//     SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s).
//
// — one 64 B cell per iteration. The program's OUTPUT is correct (`0`); only
// the closure's lifetime is wrong.
//
// THE FIX — AT THE PREDICATE (`isPlusOneClosureProducer`).
//
// The predicate is the ONE gate every discharge site asks ("does this
// expression mint a fresh +1 closure cell that the consumer must release?"),
// so the fix belongs there and not at each discharge site: the scope-end
// release of a function-typed LOCAL, the closure FIELD store's
// retain-vs-transfer decision, the call-site release of a producer ARGUMENT
// and the direct-call discharge all ask the same question and now get the
// same answer.
//
// The `??` join is admitted when its LEFT arm is a +1 producer (the RIGHT
// arm is then dead code and the join carries the LEFT arm's fresh +1), or
// when its LEFT arm is a `null` LITERAL and its RIGHT arm is a +1 producer
// (§28.3.4's K7.5 absorbing arm: the LEFT is null, so the RIGHT always runs
// and the RIGHT's fresh +1 is the join's).
//
// NO OVER-RELEASE. The join's value carries the producer's own single +1 on
// every path, so the reference the consumer discharges is the producer's own,
// once. A join whose arms are NOT producers is NOT admitted — in particular
// a join of two BORROWED arms stays a borrow (the #9529 shape), and a join
// over non-closure values is not a closure producer at all (ROW 4).
//
// ORACLE. `runAotChecked` — the checked AOT path with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. `runAot` CANNOT
// be the oracle here: it does not set `opts.sanitizeAddress`, so the leak
// would go unreported and every row would be green on the base — pinning
// nothing (lane-contract §5 requires the checked oracle for disposal /
// ownership work). The rows LOOP 200 times, so the leak cannot hide under
// the sanitizer's noise.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires,
// and the runtime's own §28.9 over-release message.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs << " allocation(s) / "
                  << leakedBytes << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    assertNoLeak(r);
}

// The program under test: `members` is the class's extra members and
// `mainBody` the body of `Main`.
std::string program(const std::string& members, const std::string& mainBody) {
    return R"BZL(
module M;
public class Program
)BZL" + members + R"BZL(
  public static method Main(): int
)BZL" + mainBody + R"BZL(
  end Main;
end Program;
)BZL";
}

// The two METHOD REFERENCES the issue's repro joins: `P` and `G` are static
// methods of the enclosing class, so each bare name is a §27.6 method
// reference that forms its own fresh closure cell (a 64 B cell, rc = 1).
const char* kTwoProducersMember =
    "  static method P(i: int): int => i;\n"
    "  static method G(i: int): int => i + 1;\n";

// A callee that CONSUMES a function value — the call-argument position, where
// the discharge is the CALL SITE's release of a producer argument rather than
// a local's scope-end release.
const char* kTakeMember =
    "  static method P(i: int): int => i;\n"
    "  static method G(i: int): int => i + 1;\n"
    "  static method Take(f: (int) -> int): int => f(3);\n";

// The loop body: 200 iterations of one statement, counting the iterations.
// Every row loops 200 times, so a per-iteration leak cannot hide under the
// sanitizer's noise.
std::string loopBody(const std::string& statement) {
    return "    var t := 0;\n"
           "    for var i in 0 ..< 200 do\n"
           "      " + statement + "\n"
           "      t := t + 1;\n"
           "    end for;\n"
           "    Console.WriteLine(t);\n"
           "    return 0;\n";
}

}  // namespace

// ===========================================================================
// ROW 1 — the issue's LITERAL repro, VERBATIM from #9531's body: a `??` join
// of two METHOD REFERENCES bound to a function-typed local. The join's value
// is the LEFT arm's fresh cell, and the local's scope-end release (§28.9) is
// what discharges it.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           issue_repro_join_of_two_method_references_spec_28_9) {
    expectClean(runAotChecked(program(kTwoProducersMember,
                                      loopBody(
                                          "var r: ((int) -> int)? := P ?? G;"))),
                0, "200\n");
}

// ===========================================================================
// ROW 2 — the ABSORBING left arm: `null ?? P`. §28.3.4's K7.5 clause — "a
// `null`-literal or bottom-typed (`throw`) arm absorbs to the other arm's
// state" — makes the join the producer's own production: the LEFT is null,
// so the RIGHT always runs, and the RIGHT's fresh +1 is the join's.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           null_left_arm_absorbs_to_the_producer_spec_28_3_4) {
    expectClean(runAotChecked(program(kTwoProducersMember,
                                      loopBody(
                                          "var r: ((int) -> int)? := null ?? P;"))),
                0, "200\n");
}

// ===========================================================================
// ROW 3 — the same join in the CALL-ARGUMENT position: the discharge is then
// the call site handing the producer's +1 to the callee (a call-bounded
// function-typed formal), not a local's scope-end release. The predicate is
// the shared gate, so the argument position is covered by the same fix.
//
// `Take(P ?? G)` invokes the LEFT arm's cell (`P`), so the result is
// `P(3) = 3`; the loop body's own counter adds 1 per iteration, so the
// program prints 200 x (3 + 1) = 800.
//
// RED on the base: 12800 B leaked in 200 allocations. GREEN with the fix.
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           join_as_a_call_argument_is_released_spec_28_9) {
    expectClean(runAotChecked(program(kTakeMember,
                                      loopBody("t := t + Take(P ?? G);"))),
                0, "800\n");
}

// ===========================================================================
// ROW 4 — the BOUNDARY CONTROL: a `??` join whose arms are BORROWED reads is
// NOT a closure producer. The predicate's gate is the ARM's shape (a +1
// closure producer), never "the expression is a `??`", so a join of two
// borrows must stay a borrow — §28.3.4's `??` row: "borrowed ⊓ borrowed =
// **borrowed** with the union of sources" — and the local that receives it
// must take NONE of the sources' references.
//
// GREEN on the base. RED under the plausible wrong fix that admits EVERY
// `??` join (the one this row exists to catch): the local's scope-end
// `bz_closure_release` would then be armed on a slot that owns no reference,
// freeing `g1`'s cell — which `g1`'s own scope-end release then frees again
// (a double free the ASan leg reports).
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           join_of_two_borrowed_arms_is_not_a_producer_spec_28_3_4) {
    expectClean(runAotChecked(program(
                  kTwoProducersMember,
                  loopBody("var g1: ((int) -> int)? := P; "
                           "var g2: ((int) -> int)? := G; "
                           "var r: ((int) -> int)? := g1 ?? g2;"))),
                0, "200\n");
}

// ===========================================================================
// fix-forward #9531 — a LEFT producer that MAY BE NULL.
//
// The first fix admitted a `??` join as +1 when its LEFT arm was a +1
// producer, and consulted the RIGHT arm only when that LEFT arm was a DIRECT
// `?.` read. But a NESTED `??` join is a producer too, and it can be null:
// `n1?.EP ?? n2?.EP` is null when both receivers are, and `null ?? hn?.EP`
// is null when `hn` is. §7.7 (v0.360) then runs the OUTER join's RIGHT arm,
// and the join's value IS that arm's — so a BORROWED right arm (a field
// read `h.F`, a local `g`) was released by the consumer as if it were +1.
// §28.9 (v0.360) gives every reference back exactly once, so the borrow's
// owner then released it a second time: "refcount over-release (closure)",
// an abort, deterministically, in plain AND ASan AOT.
//
// MEASURED on 23191a3ef (the first fix, 200 iterations): both programs below
// exit 134 with "bezel: fatal: refcount over-release (closure) — two releases
// for one reference; terminating per §28.9". On the base (no `??` arm) both
// ran clean. With the fix-forward ("may the LEFT be null?" is answered
// recursively, and a may-be-null LEFT requires a producer RIGHT) both run
// clean again.
// ===========================================================================

// A class with an EXPRESSION-bodied function-typed property `EP` (its `?.`
// read mints a fresh cell only when the receiver is non-null, #8981) and a
// function-typed FIELD `F` (a read of it is a BORROW of the object's own
// reference).
namespace {

const char* kHxClass = R"BZL(
module M;
public class Hx
  public property EP: (int) -> int => lambda(x: int) => x + 2;
  public F: (int) -> int;
  public constructor() F := lambda(x: int): int => x + 100; end constructor;
end Hx;
public class Program
  static method P(i: int): int => i;
  static method G(i: int): int => i + 1;
  static method H(i: int): int => i + 2;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      using var h := new Hx();
)BZL";

const char* kLoopEnd = R"BZL(
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// ===========================================================================
// ROW 5 — the reviewer's a25: a nested join of two `?.` reads, BOTH receivers
// null, then a BORROWED field read. The inner join is null, so the outer
// join's value is `h.F` — `h`'s own reference, which the local `r` must NOT
// release. `h.F(1)` = 101, so the program prints 200 x 101 = 20200.
//
// RED on 23191a3ef (exit 134, refcount over-release). GREEN on the base and
// with the fix-forward.
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           ff_nested_null_safenav_join_then_borrowed_field_is_not_released_spec_7_7) {
    expectClean(runAotChecked(std::string(kHxClass) +
                              "      var n1: Hx? := null; var n2: Hx? := null;\n"
                              "      var r := (n1?.EP ?? n2?.EP) ?? h.F; t := t + r(1);" +
                              kLoopEnd),
                0, "20200\n");
}

// ===========================================================================
// ROW 6 — the reviewer's a14: `(null ?? hn?.EP) ?? g` with `hn` null and `g`
// a BORROWED function-typed local. The inner join (`null` absorbing to the
// `?.` read) is null, so the outer join's value is `g` — `g`'s own reference.
// `G(1)` = 2, so the program prints 200 x 2 = 400.
//
// RED on 23191a3ef (exit 134, refcount over-release). GREEN on the base and
// with the fix-forward.
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           ff_null_absorbing_join_then_borrowed_local_is_not_released_spec_7_7) {
    expectClean(runAotChecked(std::string(kHxClass) +
                              "      var hn: Hx? := null; var g: ((int) -> int)? := G;\n"
                              "      var r: ((int) -> int)? := (null ?? hn?.EP) ?? g; t := t + r!(1);" +
                              kLoopEnd),
                0, "400\n");
}

// ===========================================================================
// ROW 7 — the "null or +1" producer CONDITIONAL on the left: `if c then P else
// null` is #9257's mixed merge, a producer whose value is null when `c` is
// false. With `c` false on every iteration the outer join's value is the
// BORROWED field read `h.F`, which must not be released. Prints 20200.
//
// RED on 23191a3ef (exit 134, refcount over-release). GREEN on the base and
// with the fix-forward.
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           ff_null_or_producer_conditional_then_borrowed_field_is_not_released_spec_7_7) {
    expectClean(runAotChecked(std::string(kHxClass) +
                              "      var c := i < 0;\n"
                              "      var r: ((int) -> int)? := (if c then P else null) ?? h.F; t := t + r!(1);" +
                              kLoopEnd),
                0, "20200\n");
}

// ===========================================================================
// ROW 8 — the NESTED PRODUCER join stays a producer: `(P ?? G) ?? H`. The
// inner join's LEFT is a method reference, which is never null (§27.6
// callocs the cell), so the inner join is never null either and the outer
// join is the inner's +1 — the fix-forward must not demote it (the
// over-conservative fix this row catches would leak `P`'s cell again).
// `P(1)` = 1, so the program prints 200.
//
// RED on the base (12800 B / 200 allocations leaked). GREEN on 23191a3ef and
// with the fix-forward.
// ===========================================================================
BEZEL_TEST(coalesce_closure_producer_arm_release_9531,
           ff_nested_producer_join_stays_a_producer_spec_28_3_4) {
    expectClean(runAotChecked(std::string(kHxClass) +
                              "      var r: ((int) -> int)? := (P ?? G) ?? H; t := t + r!(1);" +
                              kLoopEnd),
                0, "200\n");
}
