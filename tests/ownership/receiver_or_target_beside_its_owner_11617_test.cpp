// Issue #11617 — `x.Eat(move x)` gave one object to `this` and to an `owned` parameter,
// and `x.Next := x;` made an object own itself.
//
// §39.2 (v0.379): "The receiver of the call counts too, an extension method's included",
// and "So does the target of an assignment that consumes its right side".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
import System.Collections.Generic;
public class R
  public N: int;
  public owned F: R? := null;
  public owned Kids: OwningArray<R> := new OwningArray<R>();
  public constructor(n: int) N := n; end constructor;
  public method Me(): R => this;
  public method Eat(owned o: R): int => N + o.N;
  destructor N := -9; end destructor;
end R;
public extension R
  public method Bite(owned o: R): int => this.N + o.N;
end extension;
public record Held(A: R)
  public method Eat(owned o: R): int => A.N + o.N;
end Held;
public choice Slot
  Full(owned V: R),
  Empty;
  public method Eat(owned o: Slot): int => 1;
end Slot;
public class Program
  static method Take(owned r: R): int => r.N;
  static method Wrap(owned r: R?): owned R
    var w := new R(9);
    w.F := r;
    return w;
  end Wrap;
  public static method Main()
    var x := new R(1);
    )" + body + R"(
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(receiver_or_target_beside_its_owner_11617,
           receiver_of_a_consuming_call_counts_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"the binding", program("Console.WriteLine(x.Eat(move x));")},
             {"result of a borrowing call",
              program("Console.WriteLine(x.Me().Eat(move x));")},
             {"through a local", program("var b := x; Console.WriteLine(b.Eat(move x));")},
             {"extension method", program("Console.WriteLine(x.Bite(move x));")},
             {"null-conditional call",
              program("var y: R? := new R(2); Console.WriteLine(y?.Eat((move y)!) ?? 0);")},
             {"owning collection of the value", program("x.Kids.Add(move x);")},
             {"record that holds a borrow",
              program("var h := new Held(x); Console.WriteLine(h.Eat(move x));")},
             {"field that the receiver is read from",
              program("x.F := new R(2); Console.WriteLine(x.F!.Eat((move x.F)!));")},
             {"nested consume", program("Console.WriteLine(x.Eat(Wrap(move x)));")},
             {"condition", program("while x.Eat(move x) > 9 do x := new R(3); end;")},
             {"lambda body",
              program("var f := lambda(owned r: R): int => r.Eat(move r); "
                      "Console.WriteLine(f(new R(2)));")},
             {"condition in a lambda body",
              program("var f := lambda() => do var r := new R(2); if r.Eat(move r) > 1 "
                      "then return; end; end; f();")}},
            "the receiver of this call is a live borrow of it"),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"move-only receiver",
                     program("var c := Slot.Full(new R(2)); "
                             "Console.WriteLine(c.Eat(move c));")}},
                   "cannot consume `c` here: the receiver"),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"closure over the value",
                     program("var f := lambda(owned r: R): int => r.N + x.N; "
                             "Console.WriteLine(f(move x));")}},
                   "the function value that this call invokes captures it"),
        std::string{});
}

BEZEL_TEST(receiver_or_target_beside_its_owner_11617,
           holder_of_an_assignment_target_counts_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owned field", program("x.F := x;")},
             {"field of a field", program("x.F := new R(2); x.F!.F := x;")},
             {"through a local", program("var b := x; b.F := x;")},
             {"through a call", program("x.F := Wrap(move x);")},
             {"consume in one arm",
              program("x.F := (if x.N > 1 then move x else new R(2));")},
             {"owning slot", program("x.Kids.Add(new R(2)); x.Kids[0] := x;")},
             {"element of an owning literal", program("x.Kids := [new R(2), x];")},
             {"a field written after its object ended", program("x.N := Take(move x);")},
             {"field that the target is reached through",
              program("x.F := new R(2); x.F!.F := move x.F;")},
             {"the same through a call",
              program("x.F := new R(2); x.F!.F := Wrap(move x.F);")},
             {"lambda body",
              program("var f := lambda(owned r: R) => do r.F := r; end; "
                      "f(new R(2));")}},
            "the target of this assignment is reached through a live borrow of it"),
        std::string{});
}
