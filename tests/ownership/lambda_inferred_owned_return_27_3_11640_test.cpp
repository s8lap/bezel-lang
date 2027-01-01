// fix #11640 (§27.3, §38.1, v0.390): "Without a target type and without an
// ascription, the inferred return type of a lambda of either body form is `owned`
// where every returned expression gives an owned value ... A body that returns an
// owned value on one path and a borrow on another is an error." An ascription may
// say `owned`, and `move` at an inferred `owned` return is redundant.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& body) {
    return R"(
module M;
public class Item
  public N: int;
  public constructor(n: int)
    N := n;
  end constructor;
  destructor
    Console.Write("");
  end destructor;
end Item;
public class Program
  static method Run(f: () -> owned Item): int
    using var x := f();
    return x.N;
  end Run;
  public static method Main()
    using var w := new Item(5);
    var n := 0;
    for var i in 0..<50 do
)" + body + R"(
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)";
}

bool refuses(const std::string& body, const char* needle) {
    const auto r = runAot(program(body));
    return failedAtCompileTimeWithRealLocation(r) &&
           diagnosticMessageContains(r, needle);
}

}  // namespace

BEZEL_TEST(lambda_inferred_owned_return_27_3_11640, move_is_redundant_38_1) {
    BEZEL_EXPECT_TRUE(refuses(
        "var f := lambda(owned x: Item) => move x;",
        "the `move` marker is redundant on an expression body"));
    BEZEL_EXPECT_TRUE(refuses(
        "var f := lambda() => do var x := new Item(1); return move x; end;",
        "the `move` marker is redundant on a `return` operand"));
}

BEZEL_TEST(lambda_inferred_owned_return_27_3_11640, ascription_says_owned) {
    const auto r = runAotChecked(program(
        "var f := lambda(k: int): owned Item => new Item(k); "
        "using var a := f(3); n := n + a.N; "
        "n := n + Run(lambda(): owned Item => do return new Item(4); end);"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "350\n");
    BEZEL_EXPECT_TRUE(refuses("var f := lambda(): owned int => 3;",
                              "`owned` is not admissible on a lambda's return type"));
}

BEZEL_TEST(lambda_inferred_owned_return_27_3_11640, mixed_paths_ask_for_a_type) {
    BEZEL_EXPECT_TRUE(refuses(
        "var f := lambda(b: bool) => do if b then return w; end; return new Item(1); end;",
        "its return type cannot be inferred to be `owned` or not"));
}

// §36.4: the stdlib declares `OwningStack<T>.Pop(): owned T`, also where `T` is a
// type parameter of the code around the call. `Peek` lends.
std::string genericBody(const std::string& body, const std::string& main) {
    return R"(
module M;
import System.Collections.Generic;
public class Item
  public N: int;
  public constructor(n: int)
    N := n;
  end constructor;
  destructor
    Console.Write("");
  end destructor;
end Item;
public class Program
  static method Top<T>(s: OwningStack<T>, mk: () -> owned T, k: bool): owned T where T: class
    var f := lambda(b: bool) => do )" + body + R"( return s.Pop(); end;
    return f(k);
  end Top;
  static method Run<T>(f: () -> owned T): owned T => f();
  static method New(): owned Object => new Item(3);
  public static method Main()
    for var i in 0..<50 do
)" + main + R"(
    end;
  end Main;
end Program;
)";
}

BEZEL_TEST(lambda_inferred_owned_return_27_3_11640, owned_member_in_a_generic_body_36_4) {
    const auto mixed = runAot(genericBody("if b then return s.Peek(); end;", ""));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(mixed));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        mixed, "its return type cannot be inferred to be `owned` or not"));
    const auto owned = runAotChecked(genericBody(
        "if b then var n := mk(); return n; end;",
        "using var s := new OwningStack<Item>(); s.Push(new Item(1)); "
        "using var a := Top<Item>(s, lambda() => new Item(2), true); "
        "using var b := Top<Item>(s, lambda() => new Item(2), false); "
        "if i = 49 then Console.WriteLine(a.N * 10 + b.N); end;"));
    BEZEL_EXPECT_TRUE(owned.ran);
    BEZEL_EXPECT_EQ(owned.exitCode, 0);
    BEZEL_EXPECT_EQ(owned.stdoutText, "21\n");
}

// §36.2 clause 3: "At a class or interface substitution the marker has its
// ordinary transfer meaning", and `Object` is a class (§3.1).
BEZEL_TEST(lambda_inferred_owned_return_27_3_11640, owned_slot_at_object_36_2) {
    const auto r = runAotChecked(genericBody(
        "", "using var s := new OwningStack<Object>(); s.Push(new Item(1)); "
            "using var a := Run<Object>(lambda() => s.Pop()); "
            "using var b := Run<Object>(lambda() => New()); "
            "using var c := Run<Object>(New); "
            "if i = 49 then Console.WriteLine(a is Item and b is Item and c is Item); end;"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\n");
}
