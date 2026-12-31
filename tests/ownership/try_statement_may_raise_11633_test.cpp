// Issue #11633 — `try b := o; catch …` was read as if the assignment could not raise.
//
// K5.5, v0.388: "Any statement of the protected block may raise, whatever it contains, and
// leads to every `catch` arm and to the `finally`", so "the local `cur` may still hold its
// old borrow, though that assignment cannot raise".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
import System.Collections.Generic;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;
public class Program
  static method Eat(owned x: R): int => x.N;
  static method Seq(f: () -> R): IEnumerable<int>
    yield return f().N;
  end Seq;
  public static method Main()
    using var o := new R(9);
    var a := new R(1);
    var n := 0;
    )" + body + R"(
    Console.WriteLine(n);
  end Main;
end Program;
)";
}

const std::string kCatch = " catch var e: Exception => n := 1; end try; ";
const std::string kEat = "n := n + Eat(move a); n := n + b.N;";

}  // namespace

BEZEL_TEST(try_statement_may_raise_11633, old_borrow_reaches_the_catch_spec_k5_5) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"one assignment", program("var b := a; try b := o;" + kCatch + kEat)},
             {"after a declaration",
              program("var b := a; try var z := 1; b := o; n := z;" + kCatch + kEat)},
             {"assigned twice", program("var b := o; try b := a; b := o;" + kCatch + kEat)},
             {"to null", program("var b: R? := a; try b := null;" + kCatch +
                                 "n := n + Eat(move a); n := n + (b?.N ?? 0);")},
             {"in the `catch`", program("var b := a; try b := o; catch var e: Exception => do "
                                        "n := Eat(move a) + b.N; return; end; end try; b := o; "
                                        "a.Dispose();")},
             {"in the `finally`",
              program("var b := a; try b := o; finally " + kEat + " end try;")},
             {"in the `finally`, after a loop that may not assign",
              program("var b := a; try b := o; finally for var i in 0..<n do b := o; end; " +
                      kEat + " end try;")}},
            "cannot consume `a` here: the borrow held by `b` is still live"),
        std::string{});
}

// §39.2: "A borrow is live at a consume site when some path from the site reaches a later use
// of it."
BEZEL_TEST(try_statement_may_raise_11633, catch_that_reaches_no_use_runs_spec_39_2) {
    const auto after = [](const std::string& arm) {
        return program("var b := a; try Console.Write(\"\"); b := o; catch var e: Exception => " +
                       arm + " end try; n := b.N; a.Dispose();");
    };
    BEZEL_EXPECT_EQ(
        wrongRuns(
            {{"it returns", after("do n := Eat(move a); return; end;"), "9\n"},
             {"it throws", after("do n := Eat(move a); throw new Exception(\"k\"); end;"), "9\n"},
             {"it assigns the borrow", after("do a := new R(3); b := o; end;"), "9\n"},
             {"it assigns in every arm",
              after("do a := new R(3); if n = 0 then b := o; else b := a; end; end;"), "9\n"},
             {"it leaves a loop",
              program("for var i in 0..<2 do var b := a; try Console.Write(\"\"); b := o; "
                      "catch var e: Exception => do n := Eat(move a); return; end; end try; "
                      "n := n + b.N; end; a.Dispose();"),
              "18\n"},
             {"a closure read the holder in the `try`",
              program("var b := a; try n := Seq(lambda() => b).Where(lambda(x) => x >= b.N).Count(); "
                      "catch var e: Exception => do a := new R(3); a.Dispose(); return; end; "
                      "end try; n := n + b.N; a.Dispose();"),
              "2\n"},
             {"the consume stands in an arm of the `try`'s own body",
              program("var b := a; try if n = 0 then a := new R(3); b := o; end; finally "
                      "n := n + 1; end try; n := n + b.N; a.Dispose();"),
              "10\n"}}),
        std::string{});
}

BEZEL_TEST(try_statement_may_raise_11633, catch_that_reaches_a_use_is_refused_spec_39_2) {
    const auto after = [](const std::string& arm) {
        return program("var b := a; try b := o; catch var e: Exception => " + arm +
                       " end try; n := n + b.N; a.Dispose();");
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"on one path", after("do a := new R(3); if n = 0 then b := o; end; end;")},
             {"a statement in it may raise too",
              program("var b := a; try try b := o; catch var e: Exception => do "
                      "a := new R(3); b := o; end; end try; catch var e: Exception => "
                      "n := b.N; end try; a.Dispose();")},
             {"the `finally` reads",
              program("var b := a; try b := o; catch var e: Exception => do n := Eat(move a); "
                      "return; end; finally n := b.N; end try; b := o; a.Dispose();")}},
            "cannot consume `a` here: the borrow held by `b` is still live"),
        std::string{});
}

BEZEL_TEST(try_statement_may_raise_11633, field_disposed_before_the_try_spec_39_3) {
    const auto box = [](const std::string& body) {
        return R"(module M;
import System;
public class R
  public N: int := 7;
end R;
public class Box
  private owned F: R? := new R();
  public method M(): int
    var n := 0;
    F!.Dispose();
    )" + body + R"(
    return n;
  end M;
end Box;
public class Program
  public static method Main()
    using var b := new Box();
    Console.WriteLine(b.M());
  end Main;
end Program;
)";
    };
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"`catch`", box("try n := 1; catch var e: Exception => return F!.N; end try;")},
             {"`finally`", box("try n := 1; finally n := F!.N; end try;")},
             {"after both", box("try n := 1; catch var e: Exception => n := 2; end try; "
                                "n := F!.N;")}},
            "after the explicit disposal of"),
        std::string{});
}
