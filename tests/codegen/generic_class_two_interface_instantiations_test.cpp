// A generic class that lists one interface at two instantiations conforms to both
// (§11.1, §12.7, v0.377), also when it is generic itself. Its type descriptor held
// the first one only.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

BEZEL_TEST(generic_class_two_interface_instantiations, is_each_of_them_spec_12_7) {
    auto r = runAot(R"BZ(
module M;
public interface ISame<T>
  method Same(x: T): T;
end ISame;
public class Echo<U>: ISame<int>, ISame<string>, ISame<U>
  public method Same(x: int): int => x + 1;
  public method Same(x: string): string => x + "!";
  public method Same(x: U): U => x;
end Echo;
public class Program
  public static method Main()
    using var e := new Echo<bool>();
    var o: Object := e;
    Console.WriteLine($"{o is ISame<int>} {o is ISame<string>} {o is ISame<bool>} {o is ISame<char>}");
    Console.WriteLine((case o of var s: ISame<string> => s.Same("a"), _ => "none"));
    Console.WriteLine((case o of var s: ISame<int> => s.Same(1), _ => 0));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True True True False\na!\n2\n"));
}
