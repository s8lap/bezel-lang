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

// A `T?` of the interface is the nullable type of the argument (§7.2).
BEZEL_TEST(xmod_method_reference_generic_interface_11303,
           nullable_type_parameter_spec_27_6) {
    auto r = runAotModules({{"Lib", R"BZ(
module Lib;
public interface IGate<T>
  method Missing(x: T?): bool;
  method Give(x: T): T?;
end IGate;
public class Doubles: IGate<double>
  public method Missing(x: double?): bool => x is null;
  public method Give(x: double): double? => x;
end Doubles;
public class Decimals: IGate<decimal>
  public method Missing(x: decimal?): bool => x is null;
  public method Give(x: decimal): decimal? => x;
end Decimals;
)BZ"},
                            {"App", R"BZ(
module App;
import Lib;
public class Program
  public static method Main()
    using var k := new Doubles();
    using var m := new Decimals();
    var d: IGate<double> := k;
    var e: IGate<decimal> := m;
    var missing := d.Missing;
    var give := e.Give;
    Console.WriteLine($"{missing(null)} {missing(1.5)} {(give(2.5m) ?? 0m)}");
  end Main;
end Program;
)BZ"}},
                           "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True False 2.5\n"));
}
