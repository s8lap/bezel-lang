// Issues #11638 and #11639 — an element that is read from an unnamed collection, and a copy
// of a borrowing collection that a temporary holds.
//
// §41.1 *Elements that a fresh collection may own* (v0.388): "A borrowing-family collection
// that is an element of an unbound owning-family temporary, at any depth of owning-family
// collections, is read in the same way, because it ends with that temporary. … Otherwise,
// what is read from a borrowing-family temporary is sourced where its elements came from. …
// A collection that is reached from a temporary in another way, through a field, a member or
// a call that lends it, is checked against that temporary, and so is a copy of its elements.
// … An element that a terminal accessor gives carries the sources that the frame carries".
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System.Collections.Generic;
import System.Collections.Linq;
public class Item
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor Console.WriteLine($"disposed {N}"); end destructor;
end Item;
public class Tag
  public N: int;
  public constructor(n: int) N := n; end constructor;
end Tag;
public record Pair(A: Item, B: int);
public class Limit
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := 0; end destructor;
end Limit;
public class Holder
  public owned Rows: Array<Array<int>> := [[1, 2], [3]];
end Holder;
public class Program
  static method Own(): owned OwningArray<Array<Array<int>>> => [[[1, 2], [3]]];
  static method Deep(): owned OwningArray<OwningArray<Array<Array<int>>>> => [[[[1, 2], [3]]]];
  static method Make(): owned OwningArray<Item> => [new Item(1)];
  static method Nested(): owned OwningArray<OwningArray<Item>> => [[new Item(1)]];
  static method Tags(): owned Array<Tag> => [new Tag(1)];
  public static method Pick(xs: Array<Item>): owned Array<Item> => xs.ToArray();
  static method PickO(xs: OwningArray<Item>): owned Array<Item> => xs.ToArray();
  static method PickE(xs: IEnumerable<Item>): owned Array<Item> => xs.ToArray();
  static method OfPair(p: Pair): owned Array<Item> => [p.A];
  static method Above(l: Limit, xs: Array<Item>): owned Array<Item> =>
    xs.Where(lambda(x) => x.N > l.N).ToArray();
  static method Tagged(m: Dictionary<string, int>, xs: Array<Item>): owned Array<Item> =>
    xs.Where(lambda(x) => m.Count > 0).ToArray();
  static method Eat(owned o: OwningArray<Item>) => o.Dispose();
  static method After(i: Item, xs: Array<Item>): IEnumerable<Item>
    for var x in xs do if x.N > i.N then yield return x; end; end;
  end After;
  public static method Main()
    using var x := new Item(7); using var y := new Item(8);
    using var xs: Array<Item> := [x, y];
    )" + body + R"(
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(element_of_an_unnamed_collection_11638, what_ends_with_a_temporary_is_refused_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"element of an owning array", program("using var a := Own()[0].ToArray();")},
             {"two owning arrays", program("using var a := Deep()[0][0].ToArray();")},
             {"owning element", program("using var a := Nested()[0].ToArray();")},
             {"field", program("using var a := new Holder().Rows.ToArray();")},
             {"element of a copy", program("var q := Make().ToArray()[0]; Console.WriteLine(q.N);")},
             {"element of a copy that may own it",
              program("var q := Tags().ToArray()[0]; Console.WriteLine(q.N);")},
             {"element of a query",
              program("var q := Make().Where(lambda(i) => i.N > 0).First(); Console.WriteLine(q.N);")},
             {"element of an iterator that a temporary was lent to",
              program("var q := After(new Item(3), xs).First(); Console.WriteLine(q.N);")}},
            "temporary"),
        std::string());
}

BEZEL_TEST(element_of_an_unnamed_collection_11638, element_that_outlives_it_is_admitted_spec_41_1) {
    BEZEL_EXPECT_EQ(
        wrongRuns({{"index of a copy",
                    program("var q := new Pair(xs.ToArray()[1], 4); Console.WriteLine(q.A.N);"),
                    "8\ndisposed 8\ndisposed 7\n"},
                   {"accessor of a copy",
                    program("var q := new Pair(xs.ToArray().First(), 4); Console.WriteLine(q.A.N);"),
                    "7\ndisposed 8\ndisposed 7\n"}}),
        std::string());
}

BEZEL_TEST(element_of_an_unnamed_collection_11638, call_is_given_what_outlives_it_spec_41_1) {
    const std::string end = "\ndisposed 8\ndisposed 7\n";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"index", program("var q := Pick(xs)[1]; Console.WriteLine(q.N);"), "8" + end},
                   {"accessor", program("var q := Pick(xs).First(); Console.WriteLine(q.N);"),
                    "7" + end},
                   {"literal of named elements",
                    program("var q := Pick([y, x])[0]; Console.WriteLine(q.N);"), "8" + end},
                   {"query", program("var q := PickE(xs.Where(lambda(i) => i.N > 7))[0]; "
                                     "Console.WriteLine(q.N);"),
                    "8" + end},
                   {"record", program("var q := OfPair(new Pair(y, 1))[0]; Console.WriteLine(q.N);"),
                    "8" + end},
                   {"temporary that can hold no element",
                    program("var q := Above(new Limit(7), xs)[0]; Console.WriteLine(q.N);"),
                    "8" + end},
                   {"collection that can hold no element",
                    program("var q := Tagged([\"a\": 1], xs)[0]; Console.WriteLine(q.N);"),
                    "7" + end},
                   {"disposed borrowing collection",
                    program("var l: Array<Item> := [y]; var q := Pick(l)[0]; l.Dispose(); "
                            "Console.WriteLine(q.N);"),
                    "8" + end}}),
        std::string());
}

BEZEL_TEST(element_of_an_unnamed_collection_11638, call_is_given_a_temporary_that_owns_it_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"literal", program("var q := PickO([new Item(3)])[0]; Console.WriteLine(q.N);")},
                    {"call", program("var q := PickO(Make())[0]; Console.WriteLine(q.N);")}},
                   "temporary"),
        std::string());
}

BEZEL_TEST(element_of_an_unnamed_collection_11638, call_is_given_what_ends_in_a_block_spec_41_1) {
    const auto block = [](const std::string& body) {
        return program("var q: Item := x; do using var t := new Item(5); using var l: Array<Item> := [t]; " +
                       body + " end; Console.WriteLine(q.N);");
    };
    BEZEL_EXPECT_EQ(
        notRefused({{"index", block("q := Pick(l)[0];")},
                    {"accessor over a literal", block("q := Pick([t]).First();")},
                    {"named query", block("var e := l.Where(lambda(i) => i.N > 0); q := PickE(e)[0];")},
                    {"argument of a query",
                     block("using var o := Make(); q := PickE(xs.Concat(o)).Last();")}},
                   "would outlive its source"),
        std::string());
}

BEZEL_TEST(element_of_an_unnamed_collection_11638, call_is_given_what_is_consumed_later_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"index", program("var o := Make(); var q := PickO(o)[0]; Eat(move o); "
                                      "Console.WriteLine(q.N);")},
                    {"accessor", program("var o := Make(); var q := PickO(o).First(); Eat(move o); "
                                         "Console.WriteLine(q.N);")}},
                   "the borrow held by `q` is still live"),
        std::string());
}

BEZEL_TEST(element_of_an_unnamed_collection_11638, call_is_given_what_is_disposed_later_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"collection", program("var o := Make(); var q := PickO(o)[0]; o.Dispose(); "
                                           "Console.WriteLine(q.N);")},
                    {"element of a record",
                     program("var t := new Item(5); var q := OfPair(new Pair(t, 1))[0]; t.Dispose(); "
                             "Console.WriteLine(q.N);")}},
                   "after a dominating explicit Dispose()"),
        std::string());
}

BEZEL_TEST(element_of_an_unnamed_collection_11638, call_is_given_a_parameter_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"returned", program("") + R"(
public class Finder
  public method Get(xs: Array<Item>): Item => Program.Pick(xs)[0];
end Finder;
)"}},
                   "a borrow reached through parameter `xs`"),
        std::string());
}

// A source that cannot be named must not count as one that lives on.
BEZEL_TEST(element_of_an_unnamed_collection_11638, call_is_given_what_is_not_named_spec_41_1) {
    const auto block = [](const std::string& type, const std::string& read) {
        return program("var q: Item := x; do using var h: " + type + " := new Stock(); q := " + read +
                       "; end; Console.WriteLine(q.N);") +
               R"(
public class Rule
  public virtual method Of(xs: Array<Item>): owned Array<Item> => xs.ToArray();
end Rule;
public class Stock: Rule
  public owned Own: OwningArray<Item> := [new Item(5)];
  public override method Of(xs: Array<Item>): owned Array<Item> => Own.Concat(xs).ToArray();
  public static method Ask(r: Rule, xs: Array<Item>): owned Array<Item> => r.Of(xs);
  public static method operator +(a: Stock, b: Stock): owned Array<Item> =>
    a.Own.Concat(b.Own).ToArray();
end Stock;
)";
    };
    BEZEL_EXPECT_EQ(
        notRefused({{"receiver of `?.`", block("Stock?", "h?.Of(xs)!.First()")},
                    {"derived class", block("Rule", "Stock.Ask(h, xs)[0]")},
                    {"argument of a constructor", block("Stock", "new Array<Item>(1, h.Own[0])[0]")},
                    {"operand", block("Stock", "(h + h).First()")}},
                   "unbound owned temporary"),
        std::string());
}
