// Issues #11283, #10909 and #11399 — the result of a call through a function value
// lent nothing, so it outlived what the function captures and what the call passes.
//
// §36.5, *Function values*: the result's sources are the function value's own and
// what every argument contributes. §37.4: `using var` over a call without an owned
// return pins the borrow, and the object's owner disposes it.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
)" + members + R"(
public class Program
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

// `mk` makes a method reference over `c`.
const std::string relay =
    "var f: () -> int := lambda() => 1; do using var c := new R(7); "
    "var mk := lambda() => c.Get; f := mk(); end; Console.WriteLine(f());";

}  // namespace

BEZEL_TEST(function_value_result_borrow_11283,
           using_var_over_a_borrowed_result_pins_spec_37_4) {
    const auto r = bezel::test::runAotChecked(program(
        "var t := 0; for var i in 0..<50 do var k := new R(3); "
        "var f: (R) -> R := lambda(x) => x; using var c := f(k); "
        "t := t + c.N; end; Console.WriteLine(t);"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string{"150\n"});
}

BEZEL_TEST(function_value_result_borrow_11283,
           result_that_outlives_a_capture_or_an_argument_is_refused_spec_36_5) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"captured local",
              program("var k: R? := null; do using var c := new R(7); var f := "
                      "lambda() => c; k := f(); end; Console.WriteLine(k!.N);")},
             {"argument",
              program("var k: R? := null; do using var c := new R(7); var f: (R) "
                      "-> R := lambda(x) => x; k := f(c); end; "
                      "Console.WriteLine(k!.N);")},
             {"function the function returns",
              program(relay)}},
            "would outlive its source `c`"),
        std::string{});
}

// The value of a lambda that boxes a record belongs to the caller, however the lambda
// is written and wherever it comes from (§8.6, §36.6).
BEZEL_TEST(function_value_result_borrow_11283,
           boxed_result_is_released_whatever_makes_the_lambda_spec_37_4) {
    const std::string shapes = R"(
public interface IShape
  method Area(): int;
end IShape;
public record Sq(S: int): IShape
  public method Area(): int => S * S;
end Sq;
public class Holder
  public Kept: IShape? := null;
end Holder;
public class Make
  public static method See(s: IShape): int => s.Area();
  public static method Put(h: Holder, s: IShape): int h.Kept := s; return 1; end Put;
  public static method Lam(): () -> IShape => lambda() => new Sq(3);
  public method Own(): () -> IShape => lambda() => new Sq(3);
  public static method Named(): () -> IShape
    return lambda() => do var z: IShape := new Sq(3); return z; end;
  end Named;
  public static method Rec(n: int): () -> IShape
    if n > 0 then return Rec(n - 1); end;
    return lambda() => new Sq(3);
  end Rec;
  public static method Curry(n: int): () -> () -> IShape
    if n > 0 then return lambda() => Curry(n - 1)(); end;
    return lambda() => lambda() => new Sq(3);
  end Curry;
end Make;)";
    std::string wrong;
    for (const std::string function :
         {"var h: () -> IShape := lambda() => do var k := new Sq(3); return k; end;",
          "var h := Make.Lam();", "using var m := new Make(); var h := m.Own();",
          "var h := Make.Named();", "var h := Make.Rec(2);",
          "var h := Make.Curry(2)();",
          "var h: () -> IShape := lambda() => do var z: IShape := new Sq(3); var y: IShape := z; "
          "return y; end;",
          "var h: () -> IShape := lambda() => do var z: IShape := new Sq(3); var k := z.Area() + "
          "Make.See(z); return z; end;",
          "const h: () -> IShape := lambda() => new Sq(3);"}) {
        const auto r = bezel::test::runAotChecked(
            program("var t := 0; for var i in 0..<50 do " + function +
                        " using var x: IShape := h(); t := t + x.Area(); end; "
                        "Console.WriteLine(t);",
                    shapes));
        if (r.exitCode != 0 || r.stdoutText != "450\n") wrong += function + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string{});
    // The holder reads the box after the caller is done with it.
    const auto r = bezel::test::runAotChecked(
        program("using var k := new Holder(); var t := 0; for var i in 0..<50 do if i > 0 then t "
                ":= t + k.Kept!.Area() - 9; end; var h: () -> IShape := lambda() => do var z: "
                "IShape := new Sq(3); var s := $\"{Make.Put(k, z)}\"; return z; end; using var x: "
                "IShape := h(); t := t + x.Area(); end; Console.WriteLine(t);",
                shapes));
    BEZEL_EXPECT_EQ(r.stdoutText, std::string{"450\n"});
}
