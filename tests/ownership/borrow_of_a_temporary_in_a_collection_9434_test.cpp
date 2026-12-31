// Issue #9434 — `xs.Add(Make()[0])` and `var a := Make().ToArray()` over an owning collection
// that no name holds were accepted, and the collection itself was never disposed.
//
// §41.1 *Value-copy members*: "A copy of a fresh temporary's element borrows is rejected
// wherever it lands: into a binding, as `var a := LoadAll().ToArray()` and `new
// LinkedList<Item>(LoadAll())` are (K8.4), and into the receiver, as `_all.AddRange(LoadAll())`
// and `_all.AddRange(LoadAll().Where(p))` are".
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System.Collections.Generic;
import System.Collections.Linq;
public class Item
  public N: int := 7;
  public method Me(): Item => this;
end Item;
public class Box
  private owned item: Item := new Item();
  public method Lend(): Item => item;
end Box;
public class Program
  static method Make(): owned OwningArray<Item> => [new Item()];
  static method Numbers(): owned Array<int> => [1, 2];
  )" + member + R"(
  public static method Main()
    using var xs := new Array<Item>();
    )" + body + R"(
    Console.WriteLine(xs.Count);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(borrow_of_a_temporary_in_a_collection_9434, stored_element_is_refused_spec_41_1) {
    std::string wrong = notRefused(
        {{"method result", program("xs.Add(new Box().Lend());")},
         {"element", program("xs.Add(Make()[0]);")},
         {"insert", program("xs.Insert(0, new Box().Lend());")},
         {"dictionary value", program("using var d := new Dictionary<int, Item>(); d.Add(1, "
                                      "new Box().Lend());")},
         {"literal", program("using var ys: Array<Item> := [new Box().Lend()];")}},
        "over an unbound owned temporary receiver is a borrow");
    wrong += notRefused(
        {{"range", program("xs.AddRange(Make());")},
         {"filtered range", program("xs.AddRange(Make().Where(lambda(x: Item) => x.N > 1));")}},
        "the elements stored here are borrows from a temporary collection");
    BEZEL_EXPECT_EQ(wrong, std::string());
}

BEZEL_TEST(borrow_of_a_temporary_in_a_collection_9434, copy_or_query_is_refused_spec_41_1) {
    std::string wrong = notRefused(
        {{"ToArray", program("using var a := Make().ToArray();")},
         {"filtered", program("using var a := Make().Where(lambda(x: Item) => true).ToArray();")},
         {"constructor", program("using var a := new LinkedList<Item>(Make());")},
         {"return", program("using var a := Copy();", "static method Copy(): owned Array<Item> "
                                                      "return Make().ToArray(); end Copy;")}},
        "the elements of this copy are borrows from a temporary collection");
    // §39.4 *Queries over a fresh value*: a copy that borrows from another temporary is
    // not taken over by the query.
    wrong += notRefused(
        {{"query over a copy",
          program("using var q := Make().ToArray().Where(lambda(x: Item) => true);")},
         {"query over a list",
          program("using var q := new LinkedList<Item>(Make()).Where(lambda(x: Item) => true);")}},
        "this query reads a temporary collection");
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// §39.4 *Queries over a fresh value* (v0.381, #11616): the query holds the collection, so it
// may be bound. Where its elements are objects, it does not leave the body.
BEZEL_TEST(borrow_of_a_temporary_in_a_collection_9434, query_holds_a_fresh_collection_spec_39_4) {
    const std::string query = "Make().Where(lambda(x: Item) => x.N > 1)";
    const std::string yields = "static method Get(): IEnumerable<Item> ";
    const std::string use = "for var x in Get() do Console.WriteLine(x.N); end;";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"return", program(use, yields + "return " + query + "; end Get;")},
             {"expression body", program(use, yields + "=> " + query + ";")},
             {"named", program(use, yields + "var q := " + query + "; return q; end Get;")},
             {"`yield return`",
              program("for var q in All() do Console.WriteLine(q.Count()); end;",
                      "static method All(): IEnumerable<IEnumerable<Item>> yield return " + query +
                          "; end All;")},
             {"`out` parameter",
              program("Give(out var q); Console.WriteLine(q.Count());",
                      "static method Give(out q: IEnumerable<Item>) q := " + query +
                          "; end Give;")}},
            "this query holds a fresh collection, whose elements may end with it"),
        std::string());
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"bound", program("using var q := Numbers().Where(lambda(x: int) => x > 1); "
                               "Console.WriteLine(q.Sum());"),
              "2\n0\n"},
             {"numbers returned",
              program("for var n in Get() do Console.WriteLine(n); end;",
                      "static method Get(): IEnumerable<int> => Numbers().Where(lambda(x: int) => "
                      "x > 1);"),
              "2\n0\n"},
             {"dates returned",
              program("for var d in Get() do Console.WriteLine(d.Year); end;",
                      "static method Days(): owned Array<DateTime> => [new DateTime(2026, 1, 1)]; "
                      "static method Get(): IEnumerable<DateTime> => Days().Where(lambda(d: "
                      "DateTime) => d.Year > 1);"),
              "2026\n0\n"},
             {"copy of a named one returned",
              program("using var ys := Make(); for var x in Get(ys) do Console.WriteLine(x.N); end;",
                      "static method Get(ys: OwningArray<Item>): IEnumerable<Item> => "
                      "ys.ToArray().Where(lambda(x: Item) => x.N > 1);"),
              "7\n0\n"}}),
        std::string());
}

// K8.4: a literal that is an argument of a plain parameter ends with the same full
// expression as the temporary. A generic call lends what it is given (§36.5, row 5).
BEZEL_TEST(borrow_of_a_temporary_in_a_collection_9434, argument_literal_is_kept_spec_k8_4) {
    const std::string members =
        "static method Same<T>(x: T): T => x; static method Total(xs: Array<Item>): int => "
        "xs[0].N; static method Size(xs: Set<Item>): int => xs.Count; static method "
        "Lent<T>(ys: Array<T>): T => ys[0]; static method Use(x: Item): int => x.N; static method "
        "Get(ys: Array<Item>, out r: Item) r := ys[0]; end Get; static method Each(ys: "
        "Array<Item>): IEnumerable<int> for var y in ys do yield return y.N; end; end Each;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"array", program("Console.WriteLine(Total([Same<Item>(new Item())]));",
                                     members), "7\n0\n"},
                   {"set", program("Console.WriteLine(Size([Same<Item>(new Item())]));", members),
                    "1\n0\n"},
                   {"function value",
                    program("var f: (Array<Item>) -> int := lambda(ys) => ys[0].N; "
                            "Console.WriteLine(f([Same<Item>(new Item())]));", members),
                    "7\n0\n"},
                   {"result read in place",
                    program("Console.WriteLine(Lent<Item>([Same<Item>(new Item())]).N);",
                            members),
                    "7\n0\n"},
                   {"result as an argument",
                    program("Console.WriteLine(Use(Lent<Item>([Same<Item>(new Item())])));", members),
                    "7\n0\n"},
                   {"`owned` result",
                    program("using var k := Count([Same<Item>(new Item())]); "
                            "Console.WriteLine(k[0]);",
                            members + "static method Count(xs: Array<Item>): owned Array<int> => "
                                      "[xs[0].N];"),
                    "7\n0\n"},
                   {"result compared",
                    program("using var k := new Item(); Console.WriteLine(Lent<Item>([Same<Item>("
                            "new Item())]) = k);", members),
                    "False\n0\n"},
                   {"`for` source",
                    program("for var n in Each([Same<Item>(new Item())]) do Console.WriteLine(n); "
                            "end;", members),
                    "7\n0\n"}}),
        std::string());
    // The result carries the borrow on.
    BEZEL_EXPECT_EQ(
        notRefused({{"lent on", program("var a := xs.FirstOrNull(); if xs.Count = 0 then a := "
                                        "Lent<Item>([Same<Item>(new Item())]); end; "
                                        "Console.WriteLine(a!.N);", members)},
                    {"lent on by a method of the result",
                     program("using var k := new Item(); var a := k; if xs.Count = 0 then a := "
                             "Lent<Item>([Same<Item>(new Item())]).Me(); end; "
                             "Console.WriteLine(a.N);", members)},
                    {"`out` argument",
                     program("using var k := new Item(); var a := k; Get([Same<Item>(new Item())], "
                             "out a); Console.WriteLine(a.N);", members)}},
                   "a freshly-produced owned value passed as an argument"),
        std::string());
}

// §15.4: "It is admitted where the collection is itself a temporary of the same full
// expression", and "the admission does not depend on what the call returns" (#11635). A `case`
// scrutinee ends with the construct (K8.3).
BEZEL_TEST(borrow_of_a_temporary_in_a_collection_9434, literal_that_makes_an_object_spec_15_4) {
    const auto over = [](const std::string& body, const std::string& member = "") {
        return program(body, "static method Same<T>(x: T): T => x; static method Lent<T>(ys: "
                             "Array<T>): T => ys[0]; static method See(r: Reader): int => "
                             "r.First(); " + member) +
               R"(public class Reader(xs: Array<Item>)
  private _x: Item := xs[0];
  public N: int := xs[0].N;
  public method First(): int => _x.N;
end Reader;
public class Keeper
  public owned R: Reader? := null;
  public method Put(owned r: Reader): int R := r; return 1; end Put;
  public method Of(xs: Array<Item>): owned Reader => new Reader(xs);
end Keeper;
public record Pair(It: Item, K: int);
public class Holder(p: Pair) public K: int := p.K; end Holder;
)";
    };
    const std::string made = "new Reader([Same<Item>(new Item())])";
    const std::string lent = "case Lent<Item>([Same<Item>(new Item())]) of var a ";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"constructor", over("Console.WriteLine(" + made + ".First());"), "7\n0\n"},
                   {"object as an argument", over("Console.WriteLine(See(" + made + "));"),
                    "7\n0\n"},
                   {"object in an atom",
                    over("Console.WriteLine((var r := " + made + "; r.First()));"), "7\n0\n"},
                   // §17.15: "an ordinary named owned binding" within the atom.
                   {"record over a name of the atom",
                    over("Console.WriteLine((var z := new Item(); var h := new Holder(new Pair(z, "
                         "3)); h.K));"),
                    "3\n0\n"},
                   {"`case` statement",
                    over(lent + "when a.N > 1 => Console.WriteLine(a.N), _ => () end case;"),
                    "7\n0\n"},
                   {"`case` block",
                    over("var s := 0; " + lent + "=> do var n := a.N; s := n; end end case; "
                         "Console.WriteLine(s);"),
                    "7\n0\n"},
                   {"object bound",
                    over("using var r := " + made + "; Console.WriteLine(r.N);"), "7\n0\n"},
                   {"object returned",
                    over("using var r := Made(); Console.WriteLine(r.N);",
                         "static method Made(): owned Reader => " + made + ";"),
                    "7\n0\n"},
                   {"object handed on",
                    over("using var k := new Keeper(); k.Put(" + made + "); "
                         "Console.WriteLine(k.R!.N);"),
                    "7\n0\n"},
                   {"object handed on by an atom",
                    over("using var k := new Keeper(); Console.WriteLine((var r := " + made +
                         "; k.Put(move r))); Console.WriteLine(k.R!.N);"),
                    "1\n7\n0\n"},
                   {"`owned` collection",
                    over("using var h := Copy([Same<Item>(new Item())]); "
                         "Console.WriteLine(h.Count);",
                         "static method Copy(ys: Array<Item>): owned Array<Item> => [ys[0]];"),
                    "1\n0\n"},
                   {"`owned` object of a method",
                    over("using var k := new Keeper(); using var r := k.Of([Same<Item>(new "
                         "Item())]); Console.WriteLine(r.N);"),
                    "7\n0\n"}}),
        std::string());
    const std::string kept = "using var k := new Item(); var b := k; ";
    BEZEL_EXPECT_EQ(
        notRefused({{"frame",
                     over("var it := Each([Same<Item>(new Item())]); for var n in it do "
                          "Console.WriteLine(n); end;",
                          "static method Each(ys: Array<Item>): IEnumerable<int> for var y in ys do "
                          "yield return y.N; end; end Each;")},
                    {"`owned` parameter",
                     over("Console.WriteLine(Own([Same<Item>(new Item())]));",
                          "static method Own(owned ys: Array<Item>): int => ys.Count;")},
                    {"binding kept",
                     over(kept + lent + "=> b := a end case; Console.WriteLine(b.N);")},
                    {"binding kept by a method",
                     over(kept + lent + "=> b := a.Me() end case; Console.WriteLine(b.N);")},
                    {"binding captured",
                     over("var f: () -> string := lambda() => \"\"; " + lent +
                          "=> f := lambda() => $\"{a.N}\" end case; Console.WriteLine(f());")}},
                   "a freshly-produced owned value passed as an argument"),
        std::string());
}
