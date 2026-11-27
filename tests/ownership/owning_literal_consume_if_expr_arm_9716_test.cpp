// Spec-derived regression tests for issue #9716: an UNMARKED owned binding
// consumed as an element of an OWNING-family literal inside ONE arm of a
// marker-free if-expression (or `case` arm, `??` operand, member access over
// the call) written in a DISCHARGE position — a call argument of an
// expression statement, or a `return` operand (§28.3's consume table rows
// K3.1 / K7.4, §28.3.3, §20, v0.360).
//
//   var p := new Pt(i);
//   Console.WriteLine((if b then Wrap([p]).Count else 0));
//
// §28.3's consume table, row K3.1: "store into an `owned` field or
// owning-collection slot | none - the declared slot announces (marker-free) |
// moved-from", and "A *conditional* kill of any row joins to maybe-consumed
// (K7.4)". K7.4: "owned ⊓ moved-from ... = maybe-consumed — unreadable after
// the join, no flow around a back edge into a use; scope-end disposal
// per-path". §28.3.3: "after a K7.4 join to maybe-consumed the variable may
// not be read, borrowed from, or consumed ..., while scope-end auto-drop
// applies per-path". So the program compiles, `p` is disposed at scope end
// ONLY on the path that did not consume it, and a later read of `p` is
// rejected.
//
// THE DEFECT (MEASURED on r30-c1 @ 6f28a51df): `handleDischarge` only
// read-checked an argument (or a `return` operand) that was not itself a call
// or `new`, so the consume of a call nested under a member access, an
// operator, or an if-/`case`-expression arm was never recorded: the literal's
// `elementsConsumed` stayed unset, codegen never nulled `p`'s slot, and the
// collection's cascade and `p`'s scope-end free disposed the same object
// (AddressSanitizer heap-use-after-free); a later read of `p` was accepted.
//
// ORACLE: `runAotChecked` (generated-code ASan). Every accept row runs 200
// iterations, alternating the consuming arm, and pins stdout. Each reject row
// pins the existing maybe-consumed diagnostic at the real `line:column` of
// the later read. The two named controls (the consuming arm never taken, and
// the if-STATEMENT twin) are green on the base and with the fix; the other
// spec-decided twins live in the conformance corpus candidates.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <iostream>
#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// All on line 1 so the program body's own lines are countable.
constexpr const char* kPrelude =
    "module M; import System; "
    "class Pt "
    "  public v: int; "
    "  public constructor(v: int) this.v := v; end constructor; "
    "end Pt; "
    "public class Program "
    "  public static method Wrap(xs: owned OwningArray<Pt>): owned OwningArray<Pt> "
    "    return xs; "
    "  end Wrap; "
    "  public static method Cnt(xs: owned OwningArray<Pt>): int "
    "    return xs.Count; "
    "  end Cnt; "
    "  public static method Take(owned q: Pt): int return q.v; end Take; "
    "  public static method R(b: bool, i: int): int "
    "    var p := new Pt(i); "
    "    return (if b then Cnt([p]) else 0); "
    "  end R; "
    "  public static method RW(i: int): int "
    "    var p := new Pt(i); "
    "    return Wrap([p]).Count; "
    "  end RW; "
    "  public static method Main(): int\n";

std::string program(const std::string& bodyLines) {
    return std::string(kPrelude) + bodyLines + "  end Main;\nend Program;\n";
}

// The 200-iteration loop around one body statement; `p`, `b` (even `i`) and
// `ni` (null when `i mod 3 = 0`) are in scope.
std::string loop(const std::string& stmt) {
    return program(
        "    for var i in 0..<200 do\n"
        "      var p := new Pt(i);\n"
        "      var b := i mod 2 = 0;\n"
        "      var ni: int? := (if i mod 3 = 0 then null else i);\n"
        "      " + stmt + "\n"
        "    end;\n"
        "    return 0;\n");
}

// The expected stdout: one line per iteration, `f(i)`.
template <class F>
std::string lines(F f) {
    std::string out;
    for (int i = 0; i < 200; ++i) out += std::to_string(f(i)) + "\n";
    return out;
}

void expectRanClean(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

// 1-based `line:column` of byte `offset` in `src`.
std::string lineCol(const std::string& src, std::size_t offset) {
    std::size_t line = 1, last = std::string::npos;
    for (std::size_t i = 0; i < offset; ++i)
        if (src[i] == '\n') { ++line; last = i; }
    const std::size_t col = (last == std::string::npos) ? offset + 1 : offset - last;
    return std::to_string(line) + ":" + std::to_string(col);
}

// Rejected with the maybe-consumed read error on `p`, located at the later
// read: `marker` is a unique substring of `src` whose byte `markerOffset` is
// the read identifier.
void expectMaybeConsumedReadRejected(const JitResult& r, const std::string& src,
                                     const char* marker,
                                     std::size_t markerOffset) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    const std::size_t at = src.find(marker);
    BEZEL_EXPECT_TRUE(at != std::string::npos);
    const std::string needle =
        ":" + lineCol(src, at + markerOffset) +
        ": local `p` may have already been consumed on another branch and may "
        "not be read here (maybe-consumed join, §28.3)";
    bool found = false;
    std::string all;
    for (const auto& d : r.diagnostics.diagnostics()) {
        all += d.message;
        if (d.message.find(needle) != std::string::npos) found = true;
    }
    if (!found)
        std::cout << "    [ EXPECTED ] " << needle << "\n    [ GOT ] " << all << "\n";
    BEZEL_EXPECT_TRUE(found);
}

}  // namespace

// ROW 1 — the issue's repro: the owning literal consumes `p` in the THEN arm
// only. RED on the base: an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_in_one_if_expr_arm_disposes_per_path_200x_spec_28_3_k7_4) {
    expectRanClean(
        runAotChecked(loop(
            "Console.WriteLine((if b then Wrap([p]).Count else 0));")),
        lines([](int i) { return i % 2 == 0 ? 1 : 0; }));
}

// ROW 2 — the other arm READS `p` (a borrow, no consume). RED on the base:
// an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_in_then_arm_read_in_else_arm_200x_spec_28_3_3) {
    expectRanClean(
        runAotChecked(loop(
            "Console.WriteLine((if b then Wrap([p]).Count else p.v));")),
        lines([](int i) { return i % 2 == 0 ? 1 : i; }));
}

// ROW 3 — the same consume in an expression-`case` arm. RED on the base: an
// ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_in_one_case_expr_arm_disposes_per_path_200x_spec_28_3_k7_4) {
    expectRanClean(
        runAotChecked(loop(
            "Console.WriteLine((case i mod 3 of 0 => Wrap([p]).Count, _ => 0));")),
        lines([](int i) { return i % 3 == 0 ? 1 : 0; }));
}

// ROW 4 — the consume in the conditionally-evaluated right operand of `??`.
// RED on the base: an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_in_null_coalescing_rhs_disposes_per_path_200x_spec_28_3_k7_4) {
    expectRanClean(
        runAotChecked(loop("Console.WriteLine(ni ?? Cnt([p]));")),
        lines([](int i) { return i % 3 == 0 ? 1 : i; }));
}

// ROW 5 — a NESTED if-expression: the consume runs on one path of four.
// RED on the base: an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_in_nested_if_expr_arm_disposes_per_path_200x_spec_28_3_k7_4) {
    expectRanClean(
        runAotChecked(loop(
            "Console.WriteLine((if b then (if i mod 4 = 0 then Cnt([p]) else 1) "
            "else 0));")),
        lines([](int i) { return i % 2 == 0 ? 1 : 0; }));  // either inner arm prints 1
}

// ROW 6 — BOTH arms consume: `p` is moved-from after the join (no per-path
// disposal at all). RED on the base: an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_in_both_if_expr_arms_is_moved_from_200x_spec_28_3_k3_1) {
    expectRanClean(
        runAotChecked(loop(
            "Console.WriteLine((if b then Wrap([p]).Count else Cnt([p])));")),
        lines([](int) { return 1; }));
}

// ROW 7 — no conditional at all: a member access over the consuming call is
// the discharge-position operand. RED on the base: an ASan
// heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_under_member_access_argument_200x_spec_28_3_k3_1) {
    expectRanClean(
        runAotChecked(loop("Console.WriteLine(Wrap([p]).Count);")),
        lines([](int) { return 1; }));
}

// ROW 8 — the `return` operand twins: a marker-free if-expression with the
// consume in one arm (`R`) and a member access over the consuming call
// (`RW`). RED on the base: an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consume_in_return_operand_disposes_per_path_200x_spec_28_3_k7_4) {
    expectRanClean(
        runAotChecked(loop("Console.WriteLine(R(b, i) + RW(i));")),
        lines([](int i) { return (i % 2 == 0 ? 1 : 0) + 1; }));
}

// ROW 9 — a LATER statement reads `p` after the one-arm literal consume: the
// maybe-consumed join makes it unreadable (K7.4, §28.3.3). RED on the base:
// accepted, then an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           later_read_after_one_arm_literal_consume_is_rejected_spec_28_3_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var b := p.v > 3;\n"
        "    Console.WriteLine((if b then Cnt([p]) else 0)); Console.WriteLine(p.v);\n"
        "    return 0;\n");
    expectMaybeConsumedReadRejected(runAotChecked(src), src,
                                    "Console.WriteLine(p.v)", 18);
}

// ROW 10 — the marked twin: `move p` in one if-expression arm of an argument.
// RED on the base: accepted, then an ASan heap-use-after-free.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           later_read_after_one_arm_move_argument_is_rejected_spec_28_3_3) {
    const std::string src = program(
        "    var p := new Pt(8);\n"
        "    var b := p.v > 3;\n"
        "    Console.WriteLine((if b then Take(move p) else 0)); Console.WriteLine(p.v);\n"
        "    return 0;\n");
    expectMaybeConsumedReadRejected(runAotChecked(src), src,
                                    "Console.WriteLine(p.v)", 18);
}

// BOUNDARY CONTROL 1 (green on the base AND with the fix): the consuming arm
// is never taken, so `p` is disposed at scope end on every iteration and the
// other arm reads it. 200 iterations, printed.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           consuming_arm_never_taken_disposes_at_scope_end_200x_spec_28_3_3) {
    expectRanClean(
        runAotChecked(loop("Console.WriteLine((if i < 0 then Cnt([p]) else p.v));")),
        lines([](int i) { return i; }));
}

// BOUNDARY CONTROL 2 (green on the base AND with the fix): the if-STATEMENT
// twin, every branch consuming through a direct call argument. 200
// iterations, printed.
BEZEL_TEST(ownership_owning_literal_if_expr_arm_9716,
           if_statement_twin_both_branches_consume_200x_spec_28_3_k3_1) {
    expectRanClean(
        runAotChecked(loop(
            "if b then Console.WriteLine(Cnt([p])); "
            "else Console.WriteLine(Cnt([p])); end;")),
        lines([](int) { return 1; }));
}
