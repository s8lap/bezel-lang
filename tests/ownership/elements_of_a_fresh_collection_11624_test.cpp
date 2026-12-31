// Issue #11624 — a collection that a call returns may own the nodes of the literal that
// built it, and copies of its elements were kept past its end.
//
// §41.1 *Elements that a fresh collection may own* (v0.381): "what is read from an unbound
// borrowing-family temporary, directly, through a span or a `Keys` or `Values` view over it,
// or through one of its elements, is sourced at the temporary where … the type of what is
// read is an interface or a trivial-dispose class".
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System.Collections.Generic;
import System.Collections.Linq;
import System.Threading.Tasks;
public interface INum
  method Num(): int;
end INum;
public class Item: INum
  public method Num(): int => 7;
  destructor Console.WriteLine("disposed"); end destructor;
end Item;
public class Holder
  private owned _items: Array<int>;
  public constructor() _items := [5]; end constructor;
  public method Items(): Array<int> => _items;
end Holder;
public class Table
  public owned R: Array<Array<int>>;
  public constructor(owned r: Array<Array<int>>) R := r; end constructor;
  public method Count(): int => R[0].Count;
end Table;
public class Grid: IEnumerable<Array<int>>
  private owned _rows: Array<Array<int>>;
  public constructor() _rows := [[1, 2], [3]]; end constructor;
  public method GetEnumerator(): owned IEnumerator<Array<int>> => _rows.GetEnumerator();
end Grid;
public class Program
  public static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];
  static method Cube(): owned Array<Array<Array<int>>> => [[[1, 2], [3]]];
  static method Index(): owned Dictionary<string, Array<int>> => ["a": [1, 2]];
  static method Keep(owned xs: Array<Array<int>>): int => xs.Count;
  static method Listed<T>(x: T): owned Array<T>
    var r := new Array<T>(); r.Add(x); return r;
  end Listed;
  )" + member + R"(
  public static method Main()
    using var item := new Item();
    using var ws := new Array<Array<int>>();
    )" + body + R"(
    Console.WriteLine(ws.Count);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(elements_of_a_fresh_collection_11624, kept_copy_is_refused_spec_41_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"ToArray", program("using var a := Rows().ToArray();")},
             {"Sorted", program("using var a := Rows().Sorted(lambda(x, y) => x.Count - y.Count);")},
             {"ToDictionary", program("using var a := Rows().ToDictionary(lambda(r) => r.Count);")},
             {"slice", program("using var a := Rows()[0..1];")},
             {"list", program("using var a := new LinkedList<Array<int>>(Rows());")},
             {"of a query", program("using var a := Rows().Where(lambda(r) => r.Count > 1).ToArray();")},
             {"of a copy", program("using var a := Rows().ToArray().Reversed();")},
             {"of the values", program("using var a := Index().Values.ToArray();")},
             {"of the entries", program("using var a := Index().ToArray();")},
             {"of an element", program("using var a := Cube()[0].ToArray();")},
             {"of one arm",
              program("using var a := (if ws.Count = 0 then Rows() else new Array<Array<int>>())"
                      ".ToArray();")},
             {"at an interface", program("using var a := Listed<INum>(item).ToArray();")},
             {"of an awaited one",
              program("using var t := Load(); Console.WriteLine(t.Result);",
                      "static async method Get(): Task<Array<Array<int>>> await Task.Delay(1); "
                      "return [[1, 2]]; end Get; static async method Load(): Task<int> using var a "
                      ":= (await Get()).ToArray(); return a[0].Count; end Load;")},
             {"returned", program("using var a := Copy();", "static method Copy(): owned "
                                                            "Array<Array<int>> => Rows().ToArray();")},
             {"`owned` argument", program("Console.WriteLine(Keep(Rows().ToArray()));")},
             {"`owned` argument of a constructor, called",
              program("Console.WriteLine(new Table(Rows().ToArray()).Count());")},
             {"`owned` field", program("using var t := new Table(Rows()); t.R := Rows().ToArray();")},
             {"initializer of an `owned` field",
              program("", "public class Kept private owned _r: Array<Array<int>> := "
                          "Program.Rows().ToArray(); end Kept;")},
             {"into an owning collection",
              program("using var g := new OwningArray<Array<Array<int>>>(); "
                      "g.Add(Rows().ToArray());")}},
            "the elements of this copy are borrows from a temporary collection"),
        std::string());
}

BEZEL_TEST(elements_of_a_fresh_collection_11624, bulk_copy_is_refused_spec_15_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"AddRange", program("ws.AddRange(Rows());")},
             {"query", program("ws.AddRange(Rows().Where(lambda(r) => r.Count > 1));")},
             {"second source", program("ws.AddRange(ws.ToArray().Concat(Rows()));")},
             {"values", program("ws.AddRange(Index().Values);")},
             {"moved", program("var rows := Rows(); ws.AddRange(move rows);")},
             {"moved, owning",
              program("var own := new OwningArray<Item>(); own.Add(new Item()); using var xs := "
                      "new Array<Item>(); xs.AddRange(move own);")},
             {"UnionWith", program("using var s := new Set<Array<int>>(); s.UnionWith(Rows());")},
             {"CopyFrom", program("ws.AsSpan().CopyFrom(Rows().AsReadOnlySpan());")},
             {"CopyTo", program("Rows().AsSpan().CopyTo(ws.AsSpan());")}},
            "the elements stored here are borrows from a temporary collection"),
        std::string());
}

// "A borrow that is read from one is still checked against the collection (§36.4)."
BEZEL_TEST(elements_of_a_fresh_collection_11624, element_read_is_refused_spec_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused({{"element", program("var x := Rows()[0]; Console.WriteLine(x.Count);")},
                    {"element of an element",
                     program("var x := Cube()[0][0]; Console.WriteLine(x.Count);")},
                    {"First", program("var x := Rows().First(); Console.WriteLine(x.Count);")},
                    {"stored", program("ws.Add(Rows()[0]);")},
                    {"dictionary", program("var x := Index()[\"a\"]; Console.WriteLine(x.Count);")},
                    {"value view",
                     program("var x := Index().Values.First(); Console.WriteLine(x.Count);")},
                    {"method of a class",
                     program("var x := new Holder().Items(); Console.WriteLine(x.Count);")}},
                   "over an unbound owned temporary receiver is a borrow"),
        std::string());
}

// §39.4 *Queries over a fresh value*: "A result that holds a collection or an object …
// may not leave the body where its elements are of a class or interface type".
BEZEL_TEST(elements_of_a_fresh_collection_11624, query_over_an_object_is_refused_spec_39_4) {
    BEZEL_EXPECT_EQ(
        notRefused({{"returned", program("using var q := Long();",
                                         "static method Long(): IEnumerable<Array<int>> => new "
                                         "Grid().Where(lambda(r) => r.Count > 1);")}},
                   "this query holds a fresh collection"),
        std::string());
}
