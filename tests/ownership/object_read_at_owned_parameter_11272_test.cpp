// Issue #11272 — a value read at `Object`, and a `move` of an element of a borrowing
// collection, were accepted at an `owned` parameter: the callee disposed an object
// that its owner disposed again.
//
// §36.4: a read of a field, a component or an element is a borrow. §38.2: a borrow
// may not be passed where an `owned` value is required. §38.4: a non-`owned` field
// and a borrowing collection's slot admit no `move`.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class R public N: int := 1; destructor N := -9; end destructor; end R;
public record W(V: Object);
public class Program
  static method Eat(owned o: Object) Console.WriteLine("eaten"); end Eat;
  static method EatR(owned o: R) Console.WriteLine(o.N); end EatR;
  public static method Main(): int
    using var i := new R();
    var w := new W(i);
    var xs := new Array<R>();
    xs.Add(i);
    var os := new Array<Object>();
    os.Add(i);
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(object_read_at_owned_parameter_11272,
           borrow_is_refused_at_an_owned_parameter_spec_38_2) {
    BEZEL_EXPECT_EQ(
        notRefused({{"component", program("Eat(w.V);")},
                    {"element", program("Eat(os[0]);")},
                    {"boxed component", program("var b := new W(3); Eat(b.V);")},
                    {"moved element", program("EatR(move xs[0]);")},
                    {"moved element at Object", program("Eat(move os[0]);")}},
                   "a borrow cannot be passed where an `owned` value is required"),
        std::string{});
}

BEZEL_TEST(object_read_at_owned_parameter_11272,
           component_is_not_moved_spec_38_4) {
    BEZEL_EXPECT_EQ(
        notRefused({{"binding", program("using var x: Object := move w.V;")},
                    {"argument", program("Eat(move w.V);")}},
                   "`move` is not admitted on a non-`owned` field: `w.V`"),
        std::string{});
}
