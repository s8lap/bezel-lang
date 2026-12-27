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
    return Run(a, xs, ys);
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
