// Issue #11614 — `new Pair(new Cell().I, 5)` was accepted: the record kept a reference into
// an object that ends with the full expression.
//
// §9.7 (v0.381): "A borrow-bearing record may not be constructed from a temporary bound to
// one of its borrow-carrying fields. A temporary here is an unbound owned temporary (§37.6)
// or a borrow of one." §35.3 reads the rule for a choice's payload.
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Item
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor Console.WriteLine($"disposed {N}"); end destructor;
end Item;
public class Cell
  public owned I: Item;
  public owned Xs: Array<int>;
  public constructor(n: int) I := new Item(n); Xs := [n]; end constructor;
  public method Get(): Item => I;
  public method Id<T>(x: T): T => x;
  public property Prop: Item get => I; end Prop;
end Cell;
public record Pair(A: Item, B: int);
public record Maybe(A: Item?);
public record Bag(Xs: Array<int>);
public choice Ch
  Full(v: Item, n: int),
  Empty;
end Ch;
public class Program
  static method Make(): owned Cell => new Cell(5);
  static method All(): owned OwningArray<Item> => [new Item(1)];
  static method Index(): owned Dictionary<string, Array<int>> => ["a": [1, 2]];
  static method Lend(x: Item): Pair => new Pair(x, 1);
  static method Show(q: Pair): int => q.A.N + q.B;
  )" + member + R"(
  static method Run(c: Cell)
    )" + body + R"(
  end Run;
  public static method Main()
    using var c := new Cell(7);
    Run(c);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(record_over_a_borrow_of_a_temporary_11614, record_is_refused_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field", program("var q := new Pair(new Cell(6).I, 5);")},
             {"argument", program("Console.WriteLine(Show(new Pair(new Cell(6).I, 5)));")},
             {"property", program("var q := new Pair(Make().Prop, 5);")},
             {"element", program("var q := new Pair(All()[0], 5);")},
             {"value of a dictionary", program("var q := new Bag(Index()[\"a\"]);")},
             {"value view", program("var q := new Bag(Index().Values.First());")},
             {"slice", program("var q := new Bag(c.Xs[0..0]);")},
             {"one arm", program("var q := new Pair((if c.I.N = 1 then Make().I else c.I), 5);")},
             {"arms of the holder",
              program("var q := new Pair((if c.I.N = 1 then Make() else new Cell(4)).I, 5);")},
             {"moved holder", program("var k := new Cell(4); var q := new Pair((move k).I, 5);")},
             {"lent by a call", program("var q := new Pair(Lend(Make().I).A, 5);")},
             {"argument that a bare `T` lends",
              program("var q := new Pair(c.Id<Cell>(new Cell(4)).I, 5);")},
             {"`with`", program("var q := new Pair(c.I, 5); var r := q with (A := Make().I);")},
             {"lambda", program("var f := lambda(): int => new Pair(Make().I, 5).A.N;")},
             {"awaited",
              program("using var t := W(); Console.WriteLine(t.Result);",
                      "static async method Load(): Task<Cell> return new Cell(8); end Load; static "
                      "async method W(): Task<int> var q := new Pair((await Load()).I, 5); return "
                      "q.A.N; end W;")}},
            "a borrow-bearing record may not be constructed from a temporary"),
        std::string());
}

BEZEL_TEST(record_over_a_borrow_of_a_temporary_11614, choice_is_refused_spec_35_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"field", program("var q := Ch.Full(Make().I, 5);")},
                    {"element", program("var q := Ch.Full(All()[0], 5);")}},
                   "a choice that holds borrows may not be constructed from a temporary"),
        std::string());
}

// What lends is a name or `this` in each of these, and they were refused.
BEZEL_TEST(record_over_a_borrow_of_a_temporary_11614, borrow_of_a_name_is_admitted_spec_9_7) {
    BEZEL_EXPECT_EQ(
        wrongRuns({{"arms of the receiver",
                    program("using var d := new Cell(8); var q := new Pair((if c.I.N = 7 then c "
                            "else d).Get(), 5); Console.WriteLine(q.A.N);"),
                    "7\ndisposed 8\ndisposed 7\n"},
                   {"record in a copied array",
                    program("var ps := new Array<Pair>(); ps.Add(new Pair(c.I, 1)); "
                            "Console.WriteLine(Show(new Pair(ps.ToArray()[0].A, 5)));"),
                    "12\ndisposed 7\n"},
                   {"`?.`", program("var q := new Maybe(c?.I); Console.WriteLine(q.A!.N);"),
                    "7\ndisposed 7\n"},
                   {"a call on `this`",
                    program("using var o := new Program(); Console.WriteLine(o.Sum());",
                            "private owned _c: Cell := new Cell(8);\n"
                            "  method Inner(): Cell => _c;\n"
                            "  method Sum(): int => Show(new Pair(Inner().I, 1)) + "
                            "Show(new Pair(Inner().Get(), 1)) + "
                            "Show(new Pair(this.Inner().Get(), 1));"),
                    "27\ndisposed 8\ndisposed 7\n"}}),
        std::string());
}
