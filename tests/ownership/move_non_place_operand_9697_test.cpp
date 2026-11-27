// Spec-derived regression tests for issue #9697: the operand of `move` must be
// a named binding, an `owned` field or a slot of an owning collection, and "No
// other operand is admitted" (spec §28.8.1 *The `move` expression*, v0.360;
// Appendix A.7 MoveExpr: "The PrimaryExpr operand must resolve to one of three
// things ... Any other operand is a compile error"). A parenthesised `if`
// expression, expression `case` or `??` is none of the three.
//
// THE DEFECT (MEASURED on r30-c1 @ f1c27c3cd, forced ASan): `Two2([move (if c
// then p else q)], 3)` compiled with no diagnostic and died with a heap-use-
// after-free on both arms, because neither arm was marked moved-from or
// transferred. The rule is position-independent, so the rows cover an `owned`
// argument, a binding initializer, a collection-literal element (the
// reviewer's n13 probe) and a `??`. The spec-correct spelling, the marked-arm
// `(if c then move p else move q)` (§28.8.1's `using var` paragraph), is the
// admitting twin and lives in the conformance corpus candidates.
//
// ORACLE: `runAotChecked`; every row is a compile-time rejection that pins the
// specific diagnostic text.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

constexpr const char* kPrelude =
    "module M; import System;\n"
    "class Pt\n"
    "  public v: int;\n"
    "  public constructor(v: int) this.v := v; end constructor;\n"
    "end Pt;\n"
    "public class Program\n"
    "  public static method Take(p: owned Pt): int\n"
    "    using var h := move p; return h.v;\n"
    "  end Take;\n"
    "  public static method Two2(xs: owned OwningArray<Pt>, v: int): int\n"
    "    using var hold := move xs; return hold.Count + v;\n"
    "  end Two2;\n"
    "  public static method Main(): int\n"
    "    var p := new Pt(8);\n"
    "    var q := new Pt(9);\n"
    "    var n: Pt? := null;\n"
    "    var c := Console.ReadLine() = \"x\";\n";

std::string program(const std::string& body) {
    return std::string(kPrelude) + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectRejected(const JitResult& r, const char* needle) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, needle));
}

}  // namespace

// ROW 1 — the reviewer's n13 repro: a `move (if ...)` collection-literal
// element of an `owned` argument.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_non_place_operand_9697,
           move_of_parenthesised_if_literal_element_is_rejected_spec_28_8_1_a7) {
    expectRejected(
        runAotChecked(program("    Two2([move (if c then p else q)], 3);\n")),
        "`move` is not admitted on an `if` expression");
}

// ROW 2 — the same operand at an `owned` argument root.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_non_place_operand_9697,
           move_of_parenthesised_if_argument_is_rejected_spec_28_8_1_a7) {
    expectRejected(
        runAotChecked(program("    Take(move (if c then p else q));\n")),
        "`move` is not admitted on an `if` expression");
}

// ROW 3 — the same operand as a whole binding initializer.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_non_place_operand_9697,
           move_of_parenthesised_if_initializer_is_rejected_spec_28_8_1_a7) {
    expectRejected(
        runAotChecked(program("    var z := move (if c then p else q);\n")),
        "`move` is not admitted on an `if` expression");
}

// ROW 4 — a parenthesised `??` is not a movable location either (A.7's three
// shapes); axiom A7 additionally keeps the marker out of `??` operands.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_non_place_operand_9697,
           move_of_parenthesised_coalesce_is_rejected_spec_28_8_1_a7) {
    expectRejected(
        runAotChecked(program("    Take(move (n ?? p));\n")),
        "`move` is not admitted on a `??` expression");
}
