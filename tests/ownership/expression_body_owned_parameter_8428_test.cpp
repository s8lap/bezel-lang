// Issues #8428, #9894, #7905, #9133 and #7707 — a method with an expression body
// never disposed an `owned` parameter that the body does not hand on.
//
// §36.3: an `owned` parameter is an owned-state binding, which K3.14 disposes at
// the end of its scope. §22.2 gives the body `=> E` the meaning of the block
// `return E;`, whose parameters were disposed.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& members, const std::string& call) {
    return R"(module M;
import System;
import System.Text;
public class Item
  public static Live: int := 0;
  public N: int := 7;
  public constructor() Item.Live := Item.Live + 1; end constructor;
  destructor Item.Live := Item.Live - 1; end destructor;
end Item;
public choice Pick
  One(owned v: Item), Nil;
end Pick;
public interface ITake
  method Off(owned i: Item): int;
end ITake;
public class Box<T> where T: class
  public method Off(owned v: T): int => 3;
end Box;
public class X: ITake
  )" + members + R"(
  public method Off(owned i: Item): int => i.N;
  public method On(owned i: Item): owned Item => i;
  static method Any<T>(owned v: T): int where T: class => 3;
end X;
public class Program
  public static method Main(): int
    using var x := new X();
    var n := 0;
    for var i in 0..<200 do
      n := n + )" + call + R"(;
    end;
    Console.WriteLine($"{Item.Live}");
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(expression_body_owned_parameter_8428,
           parameter_the_body_keeps_is_disposed_once_spec_36_3_k3_14) {
    const std::vector<std::pair<std::string, std::string>> programs = {
        {"unread class parameter",
         program("public static method T(owned i: Item): int => 3;",
                 "X.T(new Item())")},
        {"read class parameter", program("", "x.Off(new Item())")},
        {"moved local",
         program("public static method T(owned i: Item): int => i.N; "
                 "public static method U(): int var a := new Item(); "
                 "return T(move a); end U;",
                 "X.U()")},
        {"`Array`",
         program("public static method T(owned a: Array<int>): int => a.Count;",
                 "X.T(new Array<int>())")},
        {"`StringBuilder`",
         program("public static method T(owned s: StringBuilder): int => "
                 "s.Length;",
                 "X.T(new StringBuilder())")},
        {"choice",
         program("public static method T(owned p: Pick): int => 3;",
                 "X.T(Pick.One(new Item()))")},
        {"two parameters",
         program("public static method T(owned a: Item, owned b: Item): int "
                 "=> a.N + b.N;",
                 "X.T(new Item(), new Item())")},
        {"method of a generic class",
         program("public static method U(): int using var b := new Box<Item>();"
                 " return b.Off(new Item()); end U;",
                 "X.U()")},
        {"through an interface",
         program("public static method U(t: ITake): int return "
                 "t.Off(new Item()); end U;",
                 "X.U(x)")},
    };
    std::string wrong;
    for (const auto& [label, source] : programs) {
        const auto r = runAotChecked(source);
        if (!r.ran || r.exitCode != 0 || r.stdoutText != "0\n")
            wrong += label + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

BEZEL_TEST(expression_body_owned_parameter_8428,
           parameter_moved_into_a_returned_literal_is_the_callers_spec_38_4) {
    const std::string use = " public static method U(): int using var a := "
                            "L(new Item()); return a[0]!.N; end U;";
    const std::vector<std::pair<std::string, std::string>> programs = {
        {"block body",
         program("static method L(owned i: Item): owned OwningArray<Item> "
                 "return [move i]; end L;" + use, "X.U()")},
        {"expression body",
         program("static method L(owned i: Item): owned OwningArray<Item> "
                 "=> [move i];" + use, "X.U()")},
    };
    std::string wrong;
    for (const auto& [label, source] : programs) {
        const auto r = runAotChecked(source);
        if (!r.ran || r.exitCode != 0 || r.stdoutText != "0\n")
            wrong += label + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}
