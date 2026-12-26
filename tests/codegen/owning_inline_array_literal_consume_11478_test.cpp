// #11478: an owned binding written as an element of an owning inline-array
// literal is moved into its slot (§15.1.1, §15.4, F.1 K3.1, v0.377).
//
// The literal stored the reference and left the binding owning it, so the
// binding's scope end disposed an object the array's owner disposed too. The
// binding is now emptied where the array gets an owner that disposes its slots:
// a local, a declared field, the caller of a `return`, the callee of a call.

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

bool refused(const std::string& decls, const std::string& members,
             const std::string& turn, const char* text) {
    const auto r = runAot(prog(decls, members, turn));
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(r, text);
}

}  // namespace

// The issue's repro.
BEZEL_TEST(owning_inline_array_literal_consume_11478, issue_repro_constructor_parameters) {
    BEZEL_EXPECT_EQ(out(
        "public class C\n"
        "  public O: [2 owned]Item;\n"
        "  public constructor(a: owned Item, b: owned Item) O := [a, b]; end constructor;\n"
        "end C;\n",
        "",
        "using var c := new C(new Item(1), new Item(2)); return c.O[0].N + c.O[1].N;"), "600 0\n");
}

// A local's initializer, and `a!` (§17.8: the operand itself).
BEZEL_TEST(owning_inline_array_literal_consume_11478, local_initializer_and_bang) {
    BEZEL_EXPECT_EQ(out(
        "",
        "  static method T(owned a: Item, owned b: Item?): int\n"
        "    var x: [2 owned]Item := [a, b!]; return x[0].N + x[1].N; end T;\n",
        "return T(new Item(1), new Item(2));"), "600 0\n");
}

// An assignment of the literal.
BEZEL_TEST(owning_inline_array_literal_consume_11478, reassignment) {
    BEZEL_EXPECT_EQ(out(
        "",
        "",
        "var a := new Item(3); var x: [1 owned]Item := [new Item(9)]; x := [a]; return x[0].N;"), "600 0\n");
}

// A `return` operand.
BEZEL_TEST(owning_inline_array_literal_consume_11478, return_operand) {
    BEZEL_EXPECT_EQ(out(
        "",
        "  static method T(owned a: Item): [1 owned]Item\n"
        "    return [a]; end T;\n",
        "var x := T(new Item(3)); return x[0].N;"), "600 0\n");
}

// A call argument.
BEZEL_TEST(owning_inline_array_literal_consume_11478, call_argument) {
    BEZEL_EXPECT_EQ(out(
        "",
        "  static method G(x: [1 owned]Item): int\n"
        "    return x[0].N; end G;\n"
        "  static method T(owned a: Item): int\n"
        "    return G([a]); end T;\n",
        "return T(new Item(3));"), "600 0\n");
}

// The constructor stores the array it is given, so the object owns the slots.
BEZEL_TEST(owning_inline_array_literal_consume_11478, constructor_stores_its_array_parameter) {
    BEZEL_EXPECT_EQ(out(
        "public class C\n"
        "  public O: [2 owned]Item;\n"
        "  public constructor(x: [2 owned]Item) O := x; end constructor;\n"
        "end C;\n"
        "",
        "",
        "var a := new Item(1); var b := new Item(2); using var c := new C([a, b]); return c.O[0].N + c.O[1].N;"), "600 0\n");
}

// The callee disposes its parameter on the exception edge too (§28.3).
BEZEL_TEST(owning_inline_array_literal_consume_11478, throwing_callee_disposes_its_parameter) {
    BEZEL_EXPECT_EQ(out(
        "public class Boom: Exception\n"
        "  public constructor() base(\"boom\"); end constructor;\n"
        "end Boom;\n"
        "",
        "  static method G(x: [1 owned]Item): int\n"
        "    if x[0].N > 0 then throw new Boom(); end; return x[0].N; end G;\n"
        "",
        "var a := new Item(3); var r := 0; try r := G([a]); catch Boom => r := 3; end; return r;"), "600 0\n");
}

// F.1 K3.1: the taken binding is moved-from, and a later read is an error.
BEZEL_TEST(owning_inline_array_literal_consume_11478, later_read_is_refused) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "",
        "var a := new Item(3); var x: [1 owned]Item := [a]; return x[0].N + a.N;",
        "was already moved out"));
}

// §37.4: a `using var` that owns its value cannot be moved out of.
BEZEL_TEST(owning_inline_array_literal_consume_11478, using_var_source_is_refused) {
    BEZEL_EXPECT_TRUE(refused(
        "",
        "",
        "using var a := new Item(3); var x: [1 owned]Item := [a]; return x[0].N;",
        "cannot move out of `using var`"));
}

// Control: green before the change, red under a rule that reads the literal of
// the initializer after a store: `x := [new Item(5)]` left `x` without `a`, so
// a hand-over of `x` must not take `a`.
BEZEL_TEST(owning_inline_array_literal_consume_11478, reassigned_local_does_not_take_the_first_binding) {
    BEZEL_EXPECT_EQ(out(
        "",
        "  static method A1(x: [1 owned]Item): int => x[0].N;\n",
        "var a := new Item(3); var x: [1 owned]Item := [a]; var r := A1(x); a := new Item(4); x := [new Item(5)]; var y := x; return r + y[0].N + a.N;"), "2400 0\n");
}
