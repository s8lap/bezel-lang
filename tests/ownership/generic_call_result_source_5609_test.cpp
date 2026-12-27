// #5609 — the result of a generic call could outlive the value it borrows.
//
// §36.5, row 5: a call whose declared return is a bare `T` borrows from its receiver and
// from every plain argument whose declared type mentions `T`. A function that hands out a
// `T` contributes what it captures.
#include <string>
#include <utility>
#include <vector>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& member, const std::string& use) {
    return R"(module M;
import System;
public class Item
  public N: int := 1;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end Item;
public class Fns
  public static method Apply<T>(f: () -> T): T => f();
  public static method Id<T>(x: T): T => x;
  public static method First<T>(a: T, p: (T) -> bool): T => a;
  public static method Two<T>(a: T, f: (T) -> T): T => f(a);
  public static method Out<T>(d: T, f: (out T) -> bool): T
    var r: T := d;
    if f(out r) then return r; end;
    return d;
  end Out;
end Fns;
public class Holder
  public Kept: Item?;
  public owned Own: Item?;
  public constructor(owned o: Item?) Own := o; end constructor;
  public method Get(): Item? => Own;
  public method TryGet(out r: Item): bool
    r := Own!; return true;
  end TryGet;
)" + member + R"(
end Holder;
public class Program
  public static method Main(): int
    using var h := new Holder(new Item(5)); using var p := new Item(3);
    Console.WriteLine()" + use + R"(); return 0;
  end Main;
end Program;
)";
}

std::string body(const std::string& statements) {
    return program("  public method F(): Item? " + statements + " end F;", "h.F()!.N");
}

}  // namespace

BEZEL_TEST(generic_call_result_source_5609, result_that_outlives_its_source_is_refused_spec_36_5) {
    std::vector<std::pair<std::string, std::string>> programs;
    for (const std::string statements :
         {"using var x := new Item(4); Kept := Fns.Id<Item>(x); return null;",
          "using var x := new Item(4); Kept := Fns.Apply<Item>(lambda() => x); return null;",
          "using var x := new Item(4); Kept := Fns.Apply(lambda() => x); return null;",
          "using var x := new Item(4); var g := lambda() => x; Kept := Fns.Apply<Item>(g); "
          "return null;",
          "using var x := new Item(4); var y := Fns.Apply<Item>(lambda() => x); Kept := y; "
          "return null;",
          "using var x := new Item(4); Kept := Fns.Two<Item>(Own!, lambda(i) => x); return null;",
          "var x := new Item(4); return Fns.Apply<Item>(lambda() => x);",
          "using var c := new Holder(new Item(8)); return Fns.Apply<Item?>(c.Get);",
          "using var c := new Holder(new Item(8)); return Fns.Out<Item>(Own!, c.TryGet);"})
        programs.push_back({statements, body(statements)});
    programs.push_back(
        {"owned parameter",
         program("  public method F(owned x: Item): Item return Fns.Apply<Item>(lambda() => x); "
                 "end F;",
                 "h.F(new Item(9)).N")});
    BEZEL_EXPECT_EQ(notRefused(programs, "borrow of `"), std::string{});
}

BEZEL_TEST(generic_call_result_source_5609,
           source_that_ends_under_the_result_is_refused_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"consumed",
                     program("  public static method Eat(owned x: Item) x.Dispose(); end Eat;\n"
                             "  public method F(): int var x := new Item(4); "
                             "var r := Fns.Apply<Item>(lambda() => x); Eat(move x); "
                             "return r.N; end F;",
                             "h.F()")}},
                   "cannot consume `x` here: the borrow held by `r` is still live"),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"loop",
                     program("  public method F(): int using var a := new Item(1); "
                             "var m: Item := a; for var i in [1, 2] do using var b := new Item(2); "
                             "m := Fns.Apply<Item>(lambda() => b); end for; return m.N; end F;",
                             "h.F()")}},
                   "borrow held by `m` would outlive its source `b`"),
        std::string{});
}

// Green on the base. Taking the captures of every function argument refuses `predicate`, and
// taking them at a value `T` refuses `value`.
BEZEL_TEST(generic_call_result_source_5609, function_that_hands_out_no_borrow_is_kept_spec_36_5) {
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"predicate",
              body("using var k := new Item(5); Kept := Fns.First<Item>(Own!, "
                   "lambda(i) => i.N = k.N); return Kept;"),
              "5\n"},
             {"parameter",
              program("  public method F(x: Item): int Kept := Fns.Apply<Item>(lambda() => x); "
                      "return Kept!.N; end F;",
                      "h.F(p)"),
              "3\n"},
             {"value",
              program("  public method F(): int using var k := new Item(5); "
                      "return Fns.Apply<int>(lambda() => k.N); end F;",
                      "h.F()"),
              "5\n"}}),
        std::string{});
}
