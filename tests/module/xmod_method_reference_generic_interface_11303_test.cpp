// #11303 (§27.6, §2.8.2, v0.377): a method reference through an imported generic
// interface has the signature of the interface at its arguments. It passed the
// argument on as an `int`. The issue's program needs AddressSanitizer to fail,
// because a small heap has 32-bit addresses; a `long` shows it in a plain build.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotModules;

BEZEL_TEST(xmod_method_reference_generic_interface_11303,
           argument_of_the_type_parameter_spec_27_6) {
    auto r = runAotModules({{"Lib", R"BZ(
module Lib;
public interface ISink<in T>
  method Put(x: T): string;
end ISink;
public class Longs: ISink<long>
  public method Put(x: long): string => $"{x}";
end Longs;
)BZ"},
                            {"App", R"BZ(
module App;
import Lib;
public class Program
  static method Through<T>(x: T): string where T: ISink<long>
    var f: (long) -> string := x.Put;
    return f(7000000000L);
  end Through;
  public static method Main()
    using var k := new Longs();
    var s: ISink<long> := k;
    var put := s.Put;
    Console.WriteLine(put(5000000000L) + " " + Program.Through<Longs>(k));
  end Main;
end Program;
)BZ"}},
                           "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5000000000 7000000000\n"));
}
