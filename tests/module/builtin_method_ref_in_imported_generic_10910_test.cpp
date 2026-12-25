// narrow #10910 (§27.6 Method references, §2.8.2 Exported surface, v0.377): a
// reference to a method of a built-in type in a body of an IMPORTED generic
// class. "An external instantiation behaves identically to a same-module
// instantiation of the same generic at the same arguments" (§2.8.2). The
// importer compiles these bodies again; the symbol of such a reference was not
// carried over, so the reference was null and its call crashed. MEASURED on
// r30-c1 dfeb43c72: SIGSEGV; origin/main 3450bd592 refuses the library.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::ModuleSource;

namespace {

void expectOutput(const std::string& lib, const std::string& app,
                  const std::string& out) {
    auto r = bezel::test::runAotModules(
        {ModuleSource{"Lib", lib}, ModuleSource{"App", app}}, "App");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

BEZEL_TEST(module_builtin_method_ref_in_imported_generic_10910,
           constructor_method_and_property) {
    expectOutput(R"(module Lib;
import System;
public class G<T>
  public r: string;
  public v: T;
  public constructor(x: T)
    v := x;
    var s := "ab" + 1.ToString(); var g: () -> string := s.ToUpper; r := g();
  end constructor;
  public method Has(s: string): bool
    var g: (string) -> bool := s.Contains; return g("b");
  end Has;
  public property P: int
    get => do
      var n := 41; var g: (int) -> int := n.CompareTo; return g(40);
    end;
  end P;
end G;
)",
                 R"(module App;
import System;
import Lib;
public class Program
  public static method Main(): int
    using var a := new G<long>(5000000000L); using var b := new G<string>("s");
    Console.WriteLine($"{a.r} {a.Has("abc")} {a.P} {b.r} {b.Has("c")} {b.P}");
    return 0;
  end Main;
end Program;
)",
                 "AB1 True 1 AB1 False 1\n");
}

// §27.6: the reference denotes the method of the receiver's type. A method of
// the generic class with the same name and parameters is another method.
BEZEL_TEST(module_builtin_method_ref_in_imported_generic_10910,
           class_with_a_method_of_the_same_name) {
    expectOutput(R"(module Lib;
import System;
public class G<T>
  public constructor() end constructor;
  public method ToUpper(): string => "own";
  public method R(s: string): string
    var g: () -> string := s.ToUpper; return g() + " " + this.ToUpper();
  end R;
end G;
)",
                 R"(module App;
import System;
import Lib;
public class Program
  public static method Main(): int
    using var a := new G<long>();
    Console.WriteLine(a.R("x" + 1.ToString()));
    return 0;
  end Main;
end Program;
)",
                 "X1 own\n");
}
