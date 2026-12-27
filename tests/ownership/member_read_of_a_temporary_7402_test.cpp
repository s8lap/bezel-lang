// Issue #7402 — `var y := new Box().Item;` was accepted: `y` borrows from an object that ends
// with the statement.
//
// §36.4 *Producers*: a field or property read lends from the object. K8.4: "A temporary is an
// admissible borrow source only within its boundary; a borrow or frame that would escape it is
// rejected, never lifetime-extended".
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System.Collections.Generic;
public class Item
  public N: int := 7;
end Item;
public class Box
  public owned F: Item := new Item();
  public property P: Item get => F; end P;
  public method Get(): Item => F;
end Box;
public class Outer
  public owned B: Box := new Box();
  public Maybe: Item? := null;
end Outer;
public class Program
  static method Make(): owned Box => new Box();
  )" + member + R"(
  public static method Main()
    )" + body + R"(
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(member_read_of_a_temporary_7402, it_does_not_leave_the_statement_spec_37_6) {
    std::string wrong = notRefused(
        {{"field", program("var y := new Box().F; Console.WriteLine(y.N);")},
         {"property", program("var y := Make().P; Console.WriteLine(y.N);")},
         {"member of a member", program("var y := new Outer().B.P; Console.WriteLine(y.N);")},
         {"forced", program("var y := new Outer().Maybe!; Console.WriteLine(y.N);")},
         {"assignment", program("var y: Item? := null; y := new Box().F; "
                                "Console.WriteLine(y!.N);")},
         {"arm", program("using var k := new Item(); var y := (if k.N > 3 then k else "
                         "Make().P); Console.WriteLine(y.N);")},
         {"return", program("using var p := new Program(); Console.WriteLine(p.Lend().N);",
                            "method Lend(): Item return new Box().F; end Lend;")}},
        "the member read over an unbound owned temporary receiver is a borrow");
    wrong += notRefused({{"call on a member", program("var y := new Outer().B.Get(); "
                                                      "Console.WriteLine(y.N);")}},
                        "`.Get(...)` over an unbound owned temporary receiver is a borrow");
    BEZEL_EXPECT_EQ(wrong, std::string());
}
