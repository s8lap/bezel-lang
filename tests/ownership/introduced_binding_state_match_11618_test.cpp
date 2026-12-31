// Issue #11618 — `case s of Full(var v) => do v := new Item(8); …` was accepted, and
// nothing disposed the new Item.
//
// §36.3 *State match on reassignment* (v0.379): "The binding of a pattern …, a loop
// variable over a borrowing source …, and a caught exception … are borrowed-state ones",
// and "The payload binding of an owning match … and a loop variable over a source of type
// `IOwningEnumerable<T>` … are owned-state ones".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System;
import System.Collections.Generic;
public interface INum
  method Num(): int;
end INum;
public class Item: INum
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Num(): int => N;
  destructor Console.WriteLine($"disposed {N}"); end destructor;
end Item;
public class MyEx(m: string): Exception(m)
end MyEx;
public class Keeper
  public owned Kept: Item? := null;
end Keeper;
public choice Slot
  Full(V: Item),
  Any(O: INum),
  Empty;
end Slot;
public choice Own
  Full(owned V: Item),
  Empty;
end Own;
public choice Nest
  In(I: Own),
  Empty;
end Nest;
public record Pt(A: Item, B: int);
public record Ob(O: Object);
public class Program
  static method Make(n: int): owned Item => new Item(n);
  )" + member + R"(
  static method Go(s: Slot, p: Item, g: Item?)
    )" + body + R"(
  end Go;
  public static method Main()
    using var a := new Item(1);
    Go(Slot.Full(a), a, a);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(introduced_binding_state_match_11618,
           borrowed_binding_refuses_an_owned_value_spec_36_3) {
    const std::string rest = ", _ => do end end case;";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"choice payload",
              program("case s of Full(var v) => do v := new Item(8); end" + rest)},
             {"interface payload",
              program("case s of Any(var v) => do v := Make(8); end" + rest)},
             {"type pattern",
              program("case g of var q: Item => do q := Make(8); end" + rest)},
             {"record component",
              program("case new Pt(p, 3) of Pt(var v, _) => do v := Make(8); end "
                      "end case;")},
             {"payload of a borrowed owning choice",
              program("var o := Own.Full(Make(4)); "
                      "case o of Full(var v) => do v := Make(8); end" + rest)},
             {"move-only payload",
              program("var o := Nest.In(Own.Full(Make(4))); "
                      "case o of In(var v) => do v := Own.Full(Make(6)); end" + rest)},
             {"caught exception",
              program("try throw new MyEx(\"a\"); catch var e: MyEx => do "
                      "e := new MyEx(\"b\"); end; end;")},
             {"pattern binding in a lambda",
              program("var f := lambda(t: Slot) => do case t of Full(var v) => do "
                      "v := Make(8); end" + rest + " end; f(s);")},
             {"loop variable in a lambda",
              program("var f := lambda(ys: Array<Item>) => do for var x in ys do "
                      "x := Make(9); end; end; var xs: Array<Item> := [p]; f(xs);")},
             {"collection literal",
              program("var one: Array<Array<int>> := [[1], [2, 3]]; for var r in one do r := [4]; end;")},
             {"`Object` component",
              program("case new Ob(p) of Ob(var v) => do v := Make(8); end end case;")},
             {"parameter of a lambda",
              program("var f := lambda(q: Item) => do q := Make(8); end; f(p);")}},
            "is in the BORROWED state"),
        std::string{});
}

// The displaced value leaked: nothing disposed `Item(4)`, `Item(5)` or `Item(6)`.
BEZEL_TEST(introduced_binding_state_match_11618,
           owned_binding_disposes_the_displaced_value_spec_36_3) {
    const auto payload = runAotChecked(program(
        "case Own.Full(Make(4)) of Full(var v) => do var f := lambda() => v.N; "
        "Console.WriteLine(f()); v := Make(8); Console.WriteLine(v.N); end, _ => do end "
        "end case;"));
    BEZEL_EXPECT_EQ(payload.exitCode, 0);
    BEZEL_EXPECT_EQ(payload.stdoutText,
                    std::string{"4\ndisposed 4\n8\ndisposed 8\ndisposed 1\n"});
    // The body leaves the variable owned on one path only, then on every path.
    const auto drained = runAotChecked(program(
        "using var xs: OwningArray<Item> := [Make(5), Make(6)]; for var x in xs.Drain() "
        "do if x.N = 5 then x.Dispose(); end; x := Make(9); Console.WriteLine(x.N); end; "
        "using var ys: OwningArray<INum> := [Make(7)]; for var y in ys.Drain() do "
        "y := Make(10); Console.WriteLine(y.Num()); end;"));
    BEZEL_EXPECT_EQ(drained.exitCode, 0);
    BEZEL_EXPECT_EQ(drained.stdoutText,
                    std::string{"disposed 5\n9\ndisposed 9\ndisposed 6\n9\ndisposed 9\n"
                                "disposed 7\n10\ndisposed 10\ndisposed 1\n"});
}

// Clause 4: "the store displaces nothing on the paths where" the binding is moved-from.
// Each store without `move` left the loop variable's slot holding what the field owns, and
// the end of the iteration or the next store disposed it again.
BEZEL_TEST(introduced_binding_state_match_11618,
           element_taken_on_one_path_is_not_disposed_spec_36_3) {
    const auto drained = [](const std::string& body, const std::string& before = "") {
        return program(before + "using var k := new Keeper(); using var xs: OwningArray<Item> := "
                       "[Make(5), Make(6)]; for var x in xs.Drain() do " +
                       body + " end; Console.WriteLine(k.Kept!.N);");
    };
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"not reassigned", drained("if x.N = 5 then k.Kept := x; end;"),
              "disposed 6\n5\ndisposed 5\ndisposed 1\n"},
             {"reassigned",
              drained("if x.N = 5 then k.Kept := x; end; x := Make(9); Console.WriteLine(x.N);"),
              "9\ndisposed 9\ndisposed 6\n9\ndisposed 9\n5\ndisposed 5\ndisposed 1\n"},
             {"reassigned, then moved",
              drained("if x.N = 5 then k.Kept := x!; end; x := Make(9); _ := x;"),
              "disposed 9\ndisposed 6\ndisposed 9\n5\ndisposed 5\ndisposed 1\n"},
             {"`??=`", drained("k.Kept ??= x; x := Make(9);"),
              "disposed 9\ndisposed 6\ndisposed 9\n5\ndisposed 5\ndisposed 1\n"},
             {"slot of an owning collection",
              drained("if x.N = 5 then k.Kept := Make(5); ys[0] := x!; end; x := Make(9);",
                      "using var ys: OwningArray<Item> := [Make(7)]; "),
              "disposed 7\ndisposed 9\ndisposed 6\ndisposed 9\n5\ndisposed 5\ndisposed 5\n"
              "disposed 1\n"},
             {"returned on one path",
              program("using var r := First(); Console.WriteLine(r.N);",
                      "static method First(): owned Item using var xs: OwningArray<Item> := "
                      "[Make(5), Make(6)]; for var x in xs.Drain() do if x.N = 6 then return x; "
                      "end; end; return Make(7); end First;"),
              "disposed 5\n6\ndisposed 6\ndisposed 1\n"},
             {"`y!` of a local into a slot",
              program("using var ys: OwningArray<Item> := [Make(7)]; var y := Make(8); "
                      "ys[0] := y!;"),
              "disposed 7\ndisposed 8\ndisposed 1\n"}}),
        std::string{});
}
