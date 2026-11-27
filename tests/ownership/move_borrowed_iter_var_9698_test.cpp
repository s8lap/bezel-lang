// Spec-derived regression tests for issue #9698: `move x` of the iteration
// variable of a for-in over a BORROWING source is a `move` of a borrow.
//
// The loop `for var x in xs do` over an `OwningArray<T>` (an `IEnumerable<T>`)
// binds `x` to an element borrow: spec §28.11 *No element-borrow disposal*
// ("an element borrow obtained from a borrowing-family collection — an
// indexer-get, a default-iteration variable ...") and §21.4's direct-indexed
// table ("for owning slots the array retains ownership, and the loop body sees
// a borrow that does not consume the slot"), v0.360. §28.3.7 (v0.360) gives
// `var b := owner; var c := move b; // error: b is a borrow; there is nothing
// to transfer`, and §28.8 (#395) that a moved borrow is not an owned value.
//
// THE DEFECT (MEASURED on r30-c1 @ f1c27c3cd, forced ASan): `for var x in xs
// do Two2([move x], 3); end for;` compiled with no diagnostic and died with a
// heap-use-after-free in the array's element disposal (the element was handed
// to a second owner). The reviewer's n11 probe, which used a bare `var xs`,
// saw the same program fail "intermittently" only because LeakSanitizer's
// reachability noise hid the leak of `xs`; with `using var xs` it is
// deterministic. The direct spelling `Take(move x)` was already rejected.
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
    "  public static method Two2(xs: owned OwningArray<Pt>, v: int): int\n"
    "    using var hold := move xs; return hold.Count + v;\n"
    "  end Two2;\n"
    "  public static method Main(): int\n"
    "    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];\n";

std::string program(const std::string& body) {
    return std::string(kPrelude) + body +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectRejected(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`move` is not admitted on a borrow: `x` is the iteration "
           "variable of a loop over a borrowing source"));
}

}  // namespace

// ROW 1 — the reviewer's n11 repro: `[move x]` as a literal element of an
// `owned` argument inside the loop body.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_iter_var_9698,
           move_of_iteration_variable_literal_element_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    for var x in xs do\n"
        "      Two2([move x], 3);\n"
        "    end for;\n")));
}

// ROW 2 — the same borrow moved at a binding initializer.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_iter_var_9698,
           move_of_iteration_variable_initializer_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    for var x in xs do\n"
        "      var y := move x;\n"
        "    end for;\n")));
}

// ROW 3 — the literal in a binding initializer (`recordMovesIn`'s literal arm
// reached through a declaration rather than a call).
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_iter_var_9698,
           move_of_iteration_variable_in_declared_literal_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    for var x in xs do\n"
        "      var r := Two2([move x], 3);\n"
        "    end for;\n")));
}
