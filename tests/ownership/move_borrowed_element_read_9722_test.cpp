// Spec-derived regression tests for issue #9722: `move b` of a borrow-state
// local bound from an element read THROUGH `const` or THROUGH A PLAIN ALIAS
// is a `move` of a borrow (the siblings of #9701's direct `var b := xs[0];`).
//
// Spec §28.3 (v0.360) producers table: "Indexer access `coll[i]` | Borrowed
// (source: `coll`)"; §28.11 *No element-borrow disposal* ("an element borrow
// obtained from a borrowing-family collection — an indexer-get ..."); §28.3.7
// (v0.360): `var b := owner; var c := move b; // error: b is a borrow; there is
// nothing to transfer`; §28.8 (#395): a moved borrow is not an owned value.
//
// THE DEFECT (#9722): #9701's `elementReadBorrow` fact was set only on the
// `var` declaration path, so `const b := xs[0]; var y := move b;` and the alias
// `var b := xs[0]; var c := b; var y := move c;` were still accepted and
// double-disposed the element.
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

void expectRejected(const JitResult& r, const char* name = "b") {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, (std::string("`move` is not admitted on a borrow: `") + name +
            "` is a borrow and carries no obligation to transfer")
               .c_str()));
}

}  // namespace

// ROW 1.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9722,
           move_of_const_element_read_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    const b := xs[0];\n"
        "    var y := move b;\n")));
}

// ROW 2.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9722,
           move_of_alias_of_element_read_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := xs[0];\n"
        "    var c := b;\n"
        "    var y := move c;\n")), "c");
}

// ROW 3.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9722,
           move_of_const_alias_of_element_read_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := xs[0];\n"
        "    const c := b;\n"
        "    var y := move c;\n")), "c");
}

// ROW 4.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9722,
           move_of_two_hop_alias_literal_element_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := xs[0];\n"
        "    var c := b;\n"
        "    var d := c;\n"
        "    var r := Two2([move d], 3);\n")), "d");
}
