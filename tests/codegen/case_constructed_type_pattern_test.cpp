// A constructed type as a `case` pattern (§19.3, grammar A.7 `Pattern ::= Type`,
// v0.377). The parser stopped at the `<` of its arguments, and only the binding
// form `var x: Box<int>` could be written.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

BEZEL_TEST(case_constructed_type_pattern, tests_the_instantiation_spec_19_3) {
    auto r = runAot(R"BZ(
module M;
public class Outer
  public class Box<T>
  end Box;
end Outer;
public record Pair(Left: Object, N: int);
public class Tests
  public static method Kind<T>(o: Object?): string => (case o of
    Outer.Box<T> => "box of T",
    Outer.Box<string> => "box of string",
    null => "null",
    _ => "other");
end Tests;
public class Program
  public static method Main()
    using var a := new Outer.Box<int>();
    using var b := new Outer.Box<string>();
    Console.WriteLine($"{Tests.Kind<int>(a)}, {Tests.Kind<int>(b)}, {Tests.Kind<int>(null)}, {Tests.Kind<int>("s")}");
    var o: Object := b;
    case o of
      Outer.Box<string> when 1 > 2 => Console.WriteLine("wrong"),
      Outer.Box<int> => Console.WriteLine("wrong"),
      Outer.Box<string> => Console.WriteLine("string"),
      _ => Console.WriteLine("other")
    end;
    var p := new Pair(a, 5);
    Console.WriteLine((case p of Pair(Outer.Box<int>, var n) => n, _ => 0));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("box of T, box of string, null, other\nstring\n5\n"));
}
