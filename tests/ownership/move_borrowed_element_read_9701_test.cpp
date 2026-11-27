// Spec-derived regression tests for issue #9701: `move b` of a borrow-state
// local BOUND FROM AN ELEMENT READ (`var b := xs[0];`) is a `move` of a borrow.
//
// Spec §28.3 (v0.360) producers table: "Indexer access `coll[i]` | Borrowed
// (source: `coll`)"; §28.11 *No element-borrow disposal* ("an element borrow
// obtained from a borrowing-family collection — an indexer-get ..."); §28.3.7
// (v0.360): `var b := owner; var c := move b; // error: b is a borrow; there is
// nothing to transfer`; §28.8 (#395): a moved borrow is not an owned value.
//
// THE DEFECT (MEASURED on r30-c1 @ a5d895879, forced ASan): `var b := xs[0];
// var y := move b;` over `using var xs: OwningArray<Pt>` compiled with no
// diagnostic and died with a heap-use-after-free in the array's element
// disposal (the element was handed to a second owner). `moveMarkerBorrowOperand`
// rejected a Borrowed local only when it carried a `disposeAliasSource`, which
// an element read does not record. `[move b]` as a collection-literal element
// was not checked at all, even for a bare-identifier alias (`var b := o;`).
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
        r, "`move` is not admitted on a borrow: `b` is a borrow and carries "
           "no obligation to transfer"));
}

}  // namespace

// ROW 1 — the issue's repro: the binding initializer.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9701,
           move_of_indexer_read_borrow_initializer_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := xs[0];\n"
        "    var y := move b;\n")));
}

// ROW 2 — the same borrow as a `[move b]` literal element of an `owned`
// argument.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9701,
           move_of_indexer_read_borrow_literal_element_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := xs[0];\n"
        "    var r := Two2([move b], 3);\n")));
}

// ROW 3 — the assignment spelling, into an uninitialized LHS.
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9701,
           move_of_indexer_read_borrow_assignment_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var b := xs[0];\n"
        "    var y: Pt;\n"
        "    y := move b;\n")));
}

// ROW 4 — a dictionary indexer read (stdlib §4.9 `[key: K]: V` "borrow of
// stored value").
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9701,
           move_of_dictionary_indexer_read_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var d := new OwningDictionary<string, Pt>();\n"
        "    d.Add(\"k\", new Pt(3));\n"
        "    var b := d[\"k\"];\n"
        "    var y := move b;\n")));
}

// ROW 5 — the borrowing-family `Array<Pt>` slot: its element read is a borrow
// as well (§28.3 *Indexer access*).
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9701,
           move_of_borrowing_array_element_read_borrow_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    var arr: Array<Pt> := [xs[0], xs[1]];\n"
        "    var b := arr[0];\n"
        "    var y := move b;\n")));
}

// ROW 6 — the sibling hole in the same `[move b]` arm: a borrow that DOES have
// an alias source (`var b := o;`, §28.3.7's own example shape).
// RED on the base: accepted, then a heap-use-after-free at run time.
BEZEL_TEST(ownership_move_borrowed_element_read_9701,
           move_of_alias_borrow_literal_element_is_rejected_spec_28_3_7) {
    expectRejected(runAotChecked(program(
        "    using var o := new Pt(7);\n"
        "    var b := o;\n"
        "    var r := Two2([move b], 3);\n")));
}
