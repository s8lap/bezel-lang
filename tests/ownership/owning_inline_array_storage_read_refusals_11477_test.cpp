// #11477: a binding over a storage read of a move-only value is a borrow, so a
// consuming use of it is refused (§15.3 *Local-to-local assignment*, scope
// note, v0.377), and so is a consuming use of the read itself (§36.4).
//
// Each program compiled and disposed the slots twice, or handed the callee
// slots the holder still disposes.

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

bool refused(const std::string& decls, const std::string& members,
             const std::string& turn, const char* text) {
    const auto r = runAot(prog(decls, members, turn));
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(r, text);
}

}  // namespace

// §15.3 *Return*.
BEZEL_TEST(owning_inline_array_storage_read_refusals_11477, return_of_the_binding) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "  static method T(h: H): [2 owned]Item\n"
        "    var q := h.O; return q; end T;\n",
        "using var h := new H(); var q := T(h); return q[0].N;",
        "bound to a read of storage"));
}

// The read itself, as the result (§22.2: the arrow body is the `return`).
BEZEL_TEST(owning_inline_array_storage_read_refusals_11477, arrow_body_read) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "  static method T(h: H): [2 owned]Item => h.O;\n",
        "using var h := new H(); var q := T(h); return q[0].N;",
        "cannot move a read of storage into the method's result"));
}

// §15.3 *Parameter passing*: by value-move.
BEZEL_TEST(owning_inline_array_storage_read_refusals_11477, argument) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "  static method T(a: [2 owned]Item): int\n"
        "    return a[0].N; end T;\n",
        "using var h := new H(); var q := h.O; return T(q);",
        "bound to a read of storage"));
}

// A store into an owning location takes the value.
BEZEL_TEST(owning_inline_array_storage_read_refusals_11477, store_into_owning_field) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "",
        "using var h := new H(); using var k := new H(); var q := h.O; k.O := q; return k.O[0].N;",
        "bound to a read of storage"));
}

// §39.3: the write disposed what `q` borrows. The class-typed twin was refused.
BEZEL_TEST(owning_inline_array_storage_read_refusals_11477, use_after_the_field_is_replaced) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "",
        "using var h := new H(); var q := h.O; h.O := [new Item(4), new Item(5)]; return q[0].N;",
        "use of `q` after the write to `h.O`"));
}

// A `const` over the read is the same borrow (§21.1: it owns nothing).
BEZEL_TEST(owning_inline_array_storage_read_refusals_11477, const_binding) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "  static method T(h: H): [2 owned]Item\n"
        "    const q := h.O; return q; end T;\n",
        "using var h := new H(); var q := T(h); return q[0].N;",
        "bound to a read of storage"));
}
