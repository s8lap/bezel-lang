// Issue #11054 — `lambda() => move k.G` was accepted over a property, so the
// holder's value was freed twice.
//
// §28.8.1 lists the operands `move` takes and says "No other operand is
// admitted"; §23.5 makes a property's getter lend-only. The rule was asked by
// the walks over initializers, stores, arguments and `return` (#10902). It is now
// also asked by the walk that reaches every expression of a member.
//
// On the base every program below is accepted.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class K
  public owned F: I := new I();
  public property G: I => this.F;
  public method Get(): I => this.F;
end K;
public class Program
  public static method Main(): int
    using var k := new K();
)" + body +
           R"(
    return 0;
  end Main;
end Program;
)";
}

constexpr char kMoveOfProperty[] = "`move` is not admitted on a property";

}  // namespace

BEZEL_TEST(move_of_property_read_positions_11054,
           lambda_body_is_refused_spec_28_8_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"expression body",
              program("var f: () -> owned I := lambda() => move k.G; "
                      "using var x := f();")},
             {"standard-library property",
              program("using var i := new I(); "
                      "using var l := new LinkedList<I>(); l.AddLast(i); "
                      "var f: () -> owned I := lambda() => move l.First!; "
                      "using var x := f();")},
             {"conditional arm",
              program("var f: () -> owned I := "
                      "lambda() => (if k.F.N = 7 then move k.G else new I()); "
                      "using var x := f();")},
             {"lambda in a lambda",
              program("var f: () -> (() -> owned I) := "
                      "lambda() => lambda() => move k.G; "
                      "using var x := f()();")},
             {"lambda as an argument",
              program("using var d := new OwningDictionary<string, I>(); "
                      "var x := d.GetOrAdd(\"a\", lambda() => move k.G);")}},
            kMoveOfProperty),
        "");
}
