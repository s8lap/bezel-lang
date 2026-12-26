// #11477: a read of an owning inline array (or an owning choice) out of storage
// LENDS the value (§15.3 *Local-to-local assignment*, scope note, v0.377: "a
// binding initialized from a storage read [...] is a borrow of the move-only
// value [...]: it carries no obligation and its scope end disposes nothing").
//
// The binding took a bitwise copy of the slots and its scope end disposed them;
// the holder's destructor disposed the same objects again. The ownership pass
// now records that the local is bound to a storage read, and every disposal
// site skips such a local.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// 200 turns of `Turn`. `Log.Live` counts the objects built minus the objects
// destroyed, so a slot disposed twice prints a negative number and a slot
// never disposed a positive one, without a sanitizer.
std::string prog(const std::string& decls, const std::string& members,
                 const std::string& turn) {
    return R"BZL(module M;
import System;
public class Log
  public static Live: int := 0;
end Log;
public class Item
  public N: int := 0;
  public constructor(n: int) N := n; Log.Live := Log.Live + 1; end constructor;
  destructor Log.Live := Log.Live - 1; N := -1000; end destructor;
end Item;
public choice Slot One(owned r: Item), Nil; end Slot;
public class H
  public O: [2 owned]Item := [new Item(1), new Item(2)];
  public F: Slot := Slot.One(new Item(3));
end H;
)BZL" + decls + "public class Program\n" + members +
           "  static method Turn(i: int): int\n    " + turn + R"BZL(
  end Turn;
  public static method Main(): int
    var s := 0;
    for var i in 0..<200 do s := s + Program.Turn(i); end;
    Console.WriteLine($"{s} {Log.Live}");
    return 0;
  end Main;
end Program;
)BZL";
}

std::string out(const std::string& decls, const std::string& members,
                const std::string& turn) {
    const auto r = runAot(prog(decls, members, turn));
    return r.ran ? r.stdoutText : std::string("<did not run>");
}

}  // namespace

// The issue's repro (§15.3, v0.377).
BEZEL_TEST(owning_inline_array_storage_read_11477, issue_repro_field_read) {
    BEZEL_EXPECT_EQ(out(
        "",
        "",
        "using var c := new H(); var q := c.O; return q[0].N + q[1].N;"), "600 0\n");
}

// A local declared without a value takes its state from the first store (§36.3).
BEZEL_TEST(owning_inline_array_storage_read_11477, state_taken_from_first_store) {
    BEZEL_EXPECT_EQ(out(
        "",
        "",
        "using var c := new H(); var q: [2 owned]Item; if i > 5 then q := c.O; else q := c.O; end; return q[0].N + q[1].N;"), "600 0\n");
}

// The owning choice is the other move-only value type (§35.4).
BEZEL_TEST(owning_inline_array_storage_read_11477, choice_state_taken_from_first_store) {
    BEZEL_EXPECT_EQ(out(
        "",
        "",
        "using var c := new H(); var q: Slot; q := c.F; return (case q of One(var x) => x.N, Nil => 0);"), "600 0\n");
}

// A captured binding: the capture cell disposes nothing either (§27.5).
BEZEL_TEST(owning_inline_array_storage_read_11477, captured_by_lambda) {
    BEZEL_EXPECT_EQ(out(
        "",
        "",
        "using var c := new H(); var q := c.O; var f := lambda() => q[0].N + q[1].N; return f();"), "600 0\n");
}

// borrowed ⊓ borrowed = borrowed (§7.7, §36.4).
BEZEL_TEST(owning_inline_array_storage_read_11477, coalesce_of_two_reads) {
    BEZEL_EXPECT_EQ(out(
        "",
        "",
        "using var c := new H(); using var k := new H(); var n: H? := c; var q := n?.O ?? k.O; return q[0].N + q[1].N;"), "600 0\n");
}

// §17.13: "a discard whose operand is in borrow state — `_ := b;` [...] —
// disposes nothing".
BEZEL_TEST(owning_inline_array_storage_read_11477, discard_of_the_borrow_is_cosmetic) {
    BEZEL_EXPECT_EQ(out(
        "",
        "",
        "using var c := new H(); var q := c.O; _ := q; return q[0].N + q[1].N;"), "600 0\n");
}

// Control: green before the change, red under a rule that lends every storage
// read. The class does not dispose a captured `owned` inline-array parameter,
// so the local that reads it does (§15.3: this spelling and the plain one are
// identical).
BEZEL_TEST(owning_inline_array_storage_read_11477, captured_owned_primary_parameter) {
    BEZEL_EXPECT_EQ(out(
        "public class Pp(owned x: [1 owned]Item)\n"
        "  public method F(): int\n"
        "    var q := x; return q[0].N;\n"
        "  end F;\n"
        "end Pp;\n",
        "",
        "using var p := new Pp([new Item(3)]); return p.F();"), "600 0\n");
}
