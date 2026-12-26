// Issue #7904 — an `owned` parameter of an owning choice type was disposed twice, or
// not at all, where the body is an expression (`=> …`), a lambda, or a member that
// is reached by dispatch, and where the body throws.
//
// §37.4: "An `owned` parameter is disposed at the callee's scope end, on every path
// out, unless it was moved". So a call hands the value over on every edge, whatever
// form the callee takes, and a returned parameter goes to the caller (§36.6).
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;

namespace {

// `call` runs 200 times, over `p` or over a temporary. `Go` throws every second
// time where the callee uses it.
std::string program(const std::string& calls) {
    return R"(module M;
import System;
public class Item
  public static Live: int := 0;
  public N: int := 7;
  public constructor() Item.Live := Item.Live + 1; end constructor;
  destructor Item.Live := Item.Live - 1; end destructor;
end Item;
public choice Pick One(owned v: Item), Nil; end Pick;
public class Boom
  public static method Go(n: int): int
    if n mod 2 = 1 then throw new InvalidOperationException("b"); end;
    return 1;
  end Go;
end Boom;
public interface IT
  method I(owned p: Pick, k: int): int;
end IT;
public class A: IT
  public method I(owned p: Pick, k: int): int => Boom.Go(k);
end A;
public class B: IT
  public method I(owned p: Pick, k: int): int return Boom.Go(k); end I;
end B;
public class X
  public static method Block(owned p: Pick, k: int): int return Boom.Go(k); end Block;
  public static method Arrow(owned p: Pick, k: int): int => Boom.Go(k);
  public static method Gen<T>(owned p: Pick, k: int, t: T): int => Boom.Go(k);
  public Fn: (owned Pick, int) -> int := lambda(owned p, k) => Boom.Go(k);
  public static method Same(owned p: Pick): owned Pick => p;
  public static method Cond(owned p: Pick, k: int): owned Pick
    => (if Boom.Go(k) > 0 then p else Pick.Nil);
  public static method Arm(owned p: Pick, k: int): owned Pick
    return (case k of 1 => p, _ => throw new InvalidOperationException("b"));
  end Arm;
  public static method Atom(owned p: Pick): owned Pick return (var one := 1; p); end Atom;
  public static method Read(owned p: Pick): int
    return (case p of One(v) => v.N, Nil => 0);
  end Read;
  public method Inst(owned p: Pick): owned Pick => p;
  public static method Reset(owned p: Pick): int p := Pick.Nil; return 1; end Reset;
  public static method Renew(owned p: Pick, k: int): int
    if k mod 4 < 2 then p := Pick.One(new Item()); end;
    return 1;
  end Renew;
  public static method Keep(owned p: Pick, k: int): int
    p := p;
    p := (if k mod 2 = 0 then p else Pick.Nil);
    return 1;
  end Keep;
  public static method From(owned p: Pick): int
    var q := Pick.One(new Item());
    p := q;
    return 1;
  end From;
end X;
public class Holder
  public constructor() end constructor;
  public constructor(owned p: Pick) end constructor;
end Holder;
public class Program
  public static method Main(): int
    var n := 0;
    using var a: IT := new A();
    using var b: IT := new B();
    using var x := new X();
    var fn := lambda(owned p: Pick, k: int): int => Boom.Go(k);
    var id := lambda(owned p: Pick): Pick => p;
    var some: (owned Pick, bool) -> owned Pick := lambda(owned p, k) => (if k then p else Pick.Nil);
    for var i in 0..<200 do
      var p := Pick.One(new Item());
      try
        )" + calls + R"(
      catch var e: InvalidOperationException => Console.Write(""),
      end try;
    end;
    Console.WriteLine($"{n} live {Item.Live}");
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(owned_choice_parameter_disposal_7904,
           callee_disposes_on_both_edges_spec_37_4) {
    std::string wrong;
    for (const std::string callee :
         {"X.Block(#, i)", "X.Arrow(#, i)", "X.Gen<int>(#, i, 1)", "x.Fn(#, i)",
          "fn(#, i)", "a.I(#, i)", "b.I(#, i)"})
        for (const std::string value : {"move p", "Pick.One(new Item())"}) {
            std::string call = callee;
            call.replace(call.find('#'), 1, value);
            const auto r = runAotChecked(program("n := n + " + call + ";"));
            if (checkedToolchainSkipped(r) || r.stdoutText != "100 live 0\n")
                wrong += call + " " + r.stdoutText + "; ";
        }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

BEZEL_TEST(owned_choice_parameter_disposal_7904,
           returned_parameter_goes_to_the_caller_spec_36_6) {
    std::string wrong;
    for (const std::string callee :
         {"X.Same(#)", "X.Cond(#, i * 2)", "x.Inst(#)", "id(#)",
          "X.Arm(#, 1)", "X.Atom(#)", "some(#, true)"})
        for (const std::string value : {"move p", "Pick.One(new Item())"}) {
            std::string call = callee;
            call.replace(call.find('#'), 1, value);
            const auto r = runAotChecked(
                program("var q := " + call + "; n := n + (case q of One(v) => v.N, Nil => 0);"));
            if (checkedToolchainSkipped(r) || r.stdoutText != "1400 live 0\n")
                wrong += call + " " + r.stdoutText + "; ";
        }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// §20: the selected value of an if-expression, a `case` or an atom moves.
BEZEL_TEST(owned_choice_parameter_disposal_7904,
           selected_value_moves_out_of_its_binding_spec_20) {
    std::string wrong;
    for (const std::string value :
         {"(if i mod 2 = 0 then p else Pick.Nil)",
          "(case i mod 2 of 0 => p, _ => Pick.Nil)"})
        for (const std::string use :
             {"n := n + X.Read(#);",
              "var q := #; n := n + (case q of One(v) => v.N, Nil => 0);",
              "n := n + X.Read(some(#, i mod 4 = 0)) * 2;"}) {
            std::string call = use;
            call.replace(call.find('#'), 1, value);
            const auto r = runAotChecked(program(call));
            if (checkedToolchainSkipped(r) || r.stdoutText != "700 live 0\n")
                wrong += call + " " + r.stdoutText + "; ";
        }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// §38.3: "its prior owned value is disposed (else leaks) before the overwrite".
BEZEL_TEST(owned_choice_parameter_disposal_7904,
           overwritten_parameter_drops_its_value_spec_38_3) {
    std::string wrong;
    for (const std::string callee : {"X.Reset(#)", "X.Renew(#, i)", "X.Keep(#, i)", "X.From(#)"})
        for (const std::string value :
             {"move p", "Pick.One(new Item())", "(if i mod 2 = 0 then p else Pick.Nil)"}) {
            std::string call = callee;
            call.replace(call.find('#'), 1, value);
            const auto r = runAotChecked(program("n := n + " + call + ";"));
            if (checkedToolchainSkipped(r) || r.stdoutText != "200 live 0\n")
                wrong += call + " " + r.stdoutText + "; ";
        }
    BEZEL_EXPECT_EQ(wrong, std::string());
}

// §17.8, §7.7: `o!` and `o ?? q` select an owned operand, which moves (§36.3).
BEZEL_TEST(owned_choice_parameter_disposal_7904,
           nullable_choice_moves_through_bang_and_coalesce_spec_36_3) {
    std::string wrong;
    for (const std::string value :
         {"move o!", "o ?? Pick.Nil", "m ?? Pick.One(new Item())"})
        for (const std::string use :
             {"n := n + X.Reset(#);", "n := n + one(#);",
              "using var h := new Holder(#); n := n + 1;"}) {
            std::string call = use;
            call.replace(call.find('#'), 1, value);
            const auto r = runAotChecked(program(
                "var o: Pick? := Pick.One(new Item()); var m: Pick? := null; "
                "var one := lambda(owned z: Pick): int => 1; "
                "if i mod 2 = 0 then m := Pick.One(new Item()); end; " + call));
            if (checkedToolchainSkipped(r) || r.stdoutText != "200 live 0\n")
                wrong += call + " " + r.stdoutText + "; ";
        }
    BEZEL_EXPECT_EQ(wrong, std::string());
}
