// Issue #9434 — `xs.Add(Make()[0])` and `var a := Make().ToArray()` over an owning collection
// that no name holds were accepted, and the collection itself was never disposed.
//
// §41.1 *Value-copy members*: "A copy of a fresh temporary's element borrows is rejected
// wherever it lands: into a binding, as `var a := LoadAll().ToArray()` and `new
// LinkedList<Item>(LoadAll())` are (K8.4), and into the receiver, as `_all.AddRange(LoadAll())`
// and `_all.AddRange(LoadAll().Where(p))` are". §39.4: a lazy query holds its receiver.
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
    wrong += notRefused(
        {{"query", program("using var q := Make().Where(lambda(x: Item) => true);")},
         {"chain", program("using var q := Make().Where(lambda(x: Item) => true).Select("
                           "lambda(x: Item) => x.N);")},
         {"query over numbers", program("using var q := Numbers().Where(lambda(x: int) => x > "
                                        "1);")}},
        "this query reads a temporary collection");
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// K8.4: a literal that is an argument of a plain parameter ends with the same full
// expression as the temporary. A generic call lends what it is given (§36.5, row 5).
BEZEL_TEST(borrow_of_a_temporary_in_a_collection_9434, argument_literal_is_kept_spec_k8_4) {
    const std::string members =
        "static method Same<T>(x: T): T => x; static method Total(xs: Array<Item>): int => "
        "xs[0].N; static method Size(xs: Set<Item>): int => xs.Count;";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"array", program("Console.WriteLine(Total([Same<Item>(new Item())]));",
                                     members), "7\n0\n"},
                   {"set", program("Console.WriteLine(Size([Same<Item>(new Item())]));", members),
                    "1\n0\n"}}),
        std::string());
}
