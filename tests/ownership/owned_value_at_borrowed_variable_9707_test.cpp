// Issues #9707 and #10947 — a fresh value stored in a variable that holds a borrow was
// accepted, and nothing disposed it.
//
// §36.3 *State match on reassignment*: "Assigning a borrow to an owned-state LHS, or an
// owned value to a borrowed-state LHS, is rejected". A plain class-typed parameter is a
// borrowed-state binding, and so is the variable of a loop that lends its elements (§29.2).
#include <string>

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
  static method Make(): owned R => new R(5);
  static method Run(p: R, xs: Array<R>, ys: OwningArray<R>): int
    )" + body + R"(
    return p.N;
  end Run;
  public static method Main(): int
    using var a := new R(1);
    using var xs := new Array<R>();
    xs.Add(a);
    using var ys: OwningArray<R> := [new R(2)];
    return Run(a, xs, ys) - a.N;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(owned_value_at_borrowed_variable_9707, fresh_value_is_refused_spec_36_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"loop variable", program("for var x in xs do x := new R(5); end;")},
                    {"loop over an owning collection",
                     program("for var x in ys do x := new R(5); end;")},
                    {"result of a call", program("for var x in xs do x := Make(); end;")},
                    {"parameter", program("p := new R(5);")},
                    {"parameter, on one path", program("if p.N > 0 then p := Make(); end;")},
                    {"local", program("using var a := new R(3); var b := a; b := Make(); _ := b;")}},
                   "is in the BORROWED state"),
        std::string{});
}

// `default(R?)` is the null value of the type. A variable that holds it may take either
// state (§36.4, the null row).
BEZEL_TEST(owned_value_at_borrowed_variable_9707, default_null_takes_an_owned_value_spec_36_4) {
    const std::string use = " Console.WriteLine(b!.N); b!.Dispose();";
    BEZEL_EXPECT_EQ(
        wrongRuns({{"var", program("var b := default(R?); b := new R(3);" + use), "3\n"},
                   {"annotated", program("var b: R? := default(R?); b := Make();" + use), "5\n"},
                   {"both paths", program("var b := default(R?); if p.N > 0 then b := new R(3); "
                                          "else b := Make(); end;" + use), "3\n"},
                   {"on both arms", program("var b := (if p.N > 5 then default(R?) else "
                                            "default(R?)); b := Make();" + use), "5\n"},
                   {"on one path", program("for var i in 0..<50 do var b := default(R?); if "
                                           "p.N > 0 then b := Make(); end; _ := b; end; "
                                           "Console.WriteLine(p.N);"), "1\n"},
                   {"in an atom, on one path",
                    program("for var i in 0..<50 do var b := (var z := 1; default(R?)); if p.N > 0 "
                            "then b := Make(); end; _ := b; end; Console.WriteLine(p.N);"),
                    "1\n"}}),
        std::string{});
    // The release of a joined value knows `null` only, so this stays refused.
    BEZEL_EXPECT_EQ(
        notRefused({{"beside an owned arm", program("var b := (if p.N > 0 then default(R?) else "
                                                    "Make()); _ := b;")},
                    {"in an atom", program("using var b := (if p.N > 0 then (var z := 1; "
                                           "default(R?)) else Make());")},
                    {"after `!`", program("using var b := (if p.N > 5 then default(R?)! else "
                                          "Make());")}},
                   "mix an owned value"),
        std::string{});
}
