// Issue #11536 — `class Derived(h: Holder): Base(h.F)` at an `owned` base
// parameter was accepted: the base and `h` both freed the value.
//
// §22.8: the inheritance clause calls the base constructor, so §38.2 decides its
// arguments as it does those of any call, and §36.4 says which of them lend.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& argument) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class J: I
end J;
public record R(V: Object);
public class K
  public owned F: J := new J();
  public method Get(): J => this.F;
end K;
public class Base(owned i: I?)
  public owned Z: I? := i;
end Base;
public class Derived(k: K, q: K?, s: J, xs: Array<J>): Base()" + argument + R"()
end Derived;
public class Program
  public static method Main(): int
    using var k := new K();
    using var s := new J();
    using var xs := new Array<J>();
    xs.Add(s);
    using var d := new Derived(k, k, s, xs);
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(base_clause_proven_borrow_11536,
           borrow_is_refused_in_an_inheritance_clause_spec_22_8) {
    BEZEL_EXPECT_EQ(
        notRefused({{"owned field", program("k.F")},
                    {"call", program("k.Get()")},
                    {"`?.` read", program("q?.F")},
                    {"element", program("xs[0]")},
                    {"cast", program("s as I")},
                    {"`if`", program("(if k.F.N = 7 then k.F else s)")},
                    {"binding atom", program("(var z := 1; k.F)")}},
                   "a borrow cannot be passed where an `owned` value is "
                   "required"),
        std::string());
}

namespace {

std::string own(const std::string& parameters, const std::string& argument) {
    return R"(module M;
public class I
  public N: int := 7;
end I;
public class Base(owned i: I, owned j: I)
  public owned Y: I := i;
  public owned Z: I := j;
end Base;
public class Derived()" + parameters + "): Base(" + argument + R"()
  private static owned readonly Shared: I := new I();
end Derived;
public class Program
  public static method Main(): int => 0;
end Program;
)";
}

}  // namespace

BEZEL_TEST(base_clause_proven_borrow_11536,
           static_field_or_parameter_given_twice_is_refused_in_a_clause_spec_22_8) {
    BEZEL_EXPECT_EQ(
        notRefused({{"static field", own("n: int", "Shared, new I()")}},
                   "a borrow cannot be passed where an `owned` value is "
                   "required") +
            notRefused({{"parameter given twice", own("owned a: I", "a, a")}},
                       "owned value in `a` was already moved out"),
        std::string());
}
