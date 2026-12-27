// Issue #11186 — a record built over a temporary was refused as the value of a local,
// an assignment or a return, and accepted everywhere else. Nobody owned the temporary
// there, so it leaked, and a collection kept the record.
//
// §9.7: "A borrow-bearing record may not be constructed from a temporary bound to one of
// its borrow-carrying fields." The rule names no position.
#include <string>
#include <vector>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
public class Item
  public N: int := 7;
  destructor N := -9; end destructor;
end Item;
public record Pair(It: Item, K: int);
public choice Ch
  One(A: Item),
  None;
end Ch;
public class Holder(p: Pair)
  public N: int := p.K;
end Holder;
public class Program
  static method Use(p: Pair): int => p.It.N;
  static method UseC(c: Ch): int => (case c of One(var a) => a.N, None => 0);
  )" + member + R"(
  public static method Main()
    using var kept := new Item();
    )" + body + R"(
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(record_over_a_temporary_11186, every_position_is_refused_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"collection store",
              program("using var xs := new Array<Pair>(); xs.Add(new Pair(new Item(), 1));")},
             {"argument", program("Console.WriteLine(Use(new Pair(new Item(), 1)));")},
             {"constructor argument",
              program("using var h := new Holder(new Pair(new Item(), 1)); "
                      "Console.WriteLine(h.N);")},
             {"with", program("var p := new Pair(kept, 1); Console.WriteLine(Use(p with (It := "
                              "new Item())));")},
             {"literal element",
              program("using var xs: Array<Pair> := [new Pair(new Item(), 1)]; "
                      "Console.WriteLine(xs.Count);")},
             {"yield", program("for var p in Pairs() do Console.WriteLine(p.K); end;",
                               "static method Pairs(): IEnumerable<Pair> yield return new "
                               "Pair(new Item(), 1); end Pairs;")},
             {"expression body", program("Console.WriteLine(Get());",
                                         "static method Get(): int => Use(new Pair(new Item(), "
                                         "1));")},
             {"member read", program("Console.WriteLine(new Pair(new Item(), 1).K);")},
             {"named argument of a lending call",
              program("Console.WriteLine(Use(new Pair(Same<Item>(x := new Item()), 1)));",
                      "static method Same<T>(x: T): T => x;")},
             {"clause of a binding atom",
              program("Console.WriteLine(Use(new Pair((var z := new Item(); Same(z)), 1)));",
                      "static method Same<T>(x: T): T => x;")},
             {"record given out of an atom",
              program("Console.WriteLine(Use((var z := new Item(); var p := new Pair(z, 1); "
                      "p)));")}},
            "a borrow-bearing record may not be constructed from a temporary"),
        std::string());
    // §35.3: the rule holds for a choice as well.
    BEZEL_EXPECT_EQ(
        notRefused({{"choice given out of an atom",
                     program("Console.WriteLine(UseC((var z := new Item(); Ch.One(z))));")}},
                   "a choice that holds borrows may not be constructed from a temporary"),
        std::string());
}

// §36.4: a `throw` arm gives no value. §36.5: a call lends what its arguments are.
BEZEL_TEST(record_over_a_temporary_11186, record_over_a_named_object_is_kept_spec_9_7) {
    const std::string same = "static method Same<T>(x: T): T => x;";
    std::vector<bezel::test::AcceptedProgram> programs;
    for (const std::string value :
         {"(if kept.N > 1 then kept else throw new Exception(\"x\"))",
          "(case kept.N of 7 => kept, _ => throw new Exception(\"x\"))",
          "Same<Item>(kept)", "Same<Item>(x := kept)", "f(kept)"})
        programs.push_back({value,
                            program("var f: (Item) -> Item := lambda(x) => x; "
                                    "Console.WriteLine(Use(new Pair(" + value + ", 1)));", same),
                            "7\n"});
    // §17.15: within the atom the name of a clause is a named binding.
    for (const std::string value :
         {"Use(new Pair(z, 1))", "UseC(Ch.One(z))", "var p := new Pair(z, 1); Use(p)",
          "var p := Ch.One(z); UseC(p)", "var p := new Pair(z, 1); p.It.N",
          "(case new Pair(z, 1) of var p => p.It.N)"})
        programs.push_back(
            {value, program("Console.WriteLine((var z := new Item(); " + value + "));"), "7\n"});
    BEZEL_EXPECT_EQ(wrongRuns(programs), std::string());
}
