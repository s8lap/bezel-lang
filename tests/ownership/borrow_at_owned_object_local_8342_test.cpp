// Issue #8342 — `x := p` over an `Object` local that owned its value and a plain
// parameter `p` was accepted. The local then disposed the caller's object.
//
// §36.3 *State match on reassignment*, item 1: "an owned-state LHS requires an owned
// RHS". A plain parameter is a borrowed-state binding, whatever its type.
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module P;
import System;
public class Cell
  public static N: int := 0;
  public V: int;
  public constructor(v: int) V := v; N := N + 1; end constructor;
  destructor N := N - 1; end destructor;
end Cell;
public class Program
  static method G(p: Object, k: int): int
    var x: Object := new Cell(1);
    )" + body + R"(
    return 1;
  end G;
  static method T(i: int): int using var c := new Cell(i); return G(c, i); end T;
  public static method Main(): int
    var s := 0;
    for var i in 0..<60 do s := s + T(i); end;
    Console.WriteLine($"{s} {Cell.N}");
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(borrow_at_owned_object_local_8342, unmarked_read_is_refused_spec_36_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"parameter", program("x := p;")},
             {"in a loop", program("while k > 100 do x := p; end;")},
             {"owned local", program("var y: Object := new Cell(2); x := y;")},
             {"in a lambda", program("var f: (Object) -> int := lambda(q) => do var z: Object "
                                     ":= new Cell(3); z := q; return 1; end; k := f(p);")}},
            "is in the OWNED state and the right-hand side is an unmarked read"),
        std::string());
}
