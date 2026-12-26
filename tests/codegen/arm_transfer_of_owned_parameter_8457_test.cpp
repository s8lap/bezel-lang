// Issue #8457 — `(if t then move a else new W())` was refused where `a` is an
// `owned` parameter, though a local in its place was admitted.
//
// §20: a marked branch moves "a local binding or `owned` parameter". K7.4: on the
// other branch the binding keeps its value, which is disposed at scope end.
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;

namespace {

// `F(a, c)` runs 200 times, `c` true in half of them.
std::string program(const std::string& member) {
    return R"(module M;
import System;
public interface IK
  method K(): int;
end IK;
public class W: IK
  public static Live: int := 0;
  public N: int;
  public constructor(n: int) N := n; W.Live := W.Live + 1; end constructor;
  destructor W.Live := W.Live - 1; end destructor;
  public method K(): int => N;
end W;
public class Program
  static method Take(owned w: W): int => w.N;
  static method Boom(c: bool): int
    if c then throw new InvalidOperationException("b"); end;
    return 0;
  end Boom;
  )" + member + R"(
  public static method Main(): int
    var n := 0;
    for var i in 0..<200 do
      try
        using var r := F(new W(3), i < 100); n := n + r.K();
      catch var e: InvalidOperationException => do n := n + 1; end,
      end try;
    end;
    Console.WriteLine($"{n} live {W.Live}");
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(arm_transfer_of_owned_parameter_8457,
           other_branch_disposes_the_parameter_spec_20_38_4) {
    struct Case {
        const char* member;
        const char* expected;
    };
    std::string wrong;
    for (const Case& c : {
             Case{"static method F(owned a: W, c: bool): owned W => "
                  "(if c then move a else new W(4));",
                  "700 live 0\n"},
             Case{"static method F(owned a: W, c: bool): owned W return "
                  "(case c of true => move a, _ => new W(5)); end F;",
                  "800 live 0\n"},
             Case{"static method F(owned a: W?, c: bool): owned W return "
                  "(if c then new W(4) else (move a)!); end F;",
                  "700 live 0\n"},
             Case{"static method F(owned a: IK, c: bool): owned IK var x: IK := "
                  "(if c then move a else new W(4)); return x; end F;",
                  "700 live 0\n"},
             Case{"static method F(owned a: W, c: bool): owned W return new W("
                  "Take((if c then move a else new W(4)))); end F;",
                  "700 live 0\n"},
             // The call throws before, and after, the transfer.
             Case{"static method F(owned a: W, c: bool): owned W var z := Boom(c); "
                  "return (if c then move a else new W(4)); end F;",
                  "500 live 0\n"},
             Case{"static method F(owned a: W, c: bool): owned W var x := "
                  "(if c then move a else new W(4)); var z := Boom(c); "
                  "return x; end F;",
                  "500 live 0\n"},
             // Another path returns the parameter, moves it, or disposes it.
             Case{"static method F(owned a: W, c: bool): owned W if c then return a; "
                  "end; return (if c then move a else new W(4)); end F;",
                  "700 live 0\n"},
             Case{"static method F(owned a: W, c: bool): owned W if c then return "
                  "new W(Take(move a)); end; return (if c then move a else "
                  "new W(4)); end F;",
                  "700 live 0\n"},
             Case{"static method F(owned a: W, c: bool): owned W if c then "
                  "a.Dispose(); return new W(1); end; return (if c then move a else "
                  "new W(4)); end F;",
                  "500 live 0\n"},
         }) {
        const auto r = runAotChecked(program(c.member));
        if (checkedToolchainSkipped(r) || r.stdoutText != c.expected)
            wrong += std::string(c.member) + " " + r.stdoutText + "; ";
    }
    BEZEL_EXPECT_EQ(wrong, std::string());
}
