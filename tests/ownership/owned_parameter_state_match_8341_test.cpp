// #8341 — an unmarked `owned` parameter was accepted at an owned local or parameter.
//
// §36.3 *State match on reassignment*, item 1: "an owned-state LHS requires an owned RHS — a
// fresh producer, or a named owned binding under the explicit transfer marker". An unmarked
// read of a parameter is a borrow. The old value leaked, and at a local both names disposed
// the new one.
#include <string>
#include <utility>
#include <vector>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& type, const std::string& fresh,
                    const std::string& body) {
    return R"(module M;
import System; import System.Collections; import System.Collections.Generic;
public class R
  public N: int := 7;
  destructor N := -9; end destructor;
end R;
public class Program
  static method F(owned p: )" + type + ", owned q: " + type + "): ()\n    " + body + R"(
  end F;
  public static method Main(): int
    for var i in 0..<50 do F()" + fresh + ", " + fresh + R"(); end;
    Console.WriteLine("done"); return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(owned_parameter_state_match_8341, unmarked_parameter_is_refused_spec_36_3) {
    std::vector<std::pair<std::string, std::string>> programs;
    for (const std::string body :
         {"p := q;", "p := q!;", "var k := new R(); k := q;",
          "if p.N > 1 then p := q; end;",
          "var g := lambda() => do var k := new R(); k := q; end; g();",
          "var g := lambda(owned y: R, owned z: R) => do y := z; end; g(new R(), new R());"})
        programs.push_back({body, program("R", "new R()", body + " p.Dispose();")});
    programs.push_back({"array", program("Array<int>", "[1, 2]", "p := q; p.Dispose();")});
    programs.push_back(
        {"collection", program("OwningArray<R>", "new OwningArray<R>()", "p := q; p.Dispose();")});
    BEZEL_EXPECT_EQ(notRefused(programs, "` is in the OWNED state and"), std::string{});
}

// Green on the base. A check that ignores the state of the left side refuses `borrow`.
BEZEL_TEST(owned_parameter_state_match_8341, borrowed_and_marked_are_kept_spec_36_3) {
    BEZEL_EXPECT_EQ(
        wrongRuns({{"borrow", program("R", "new R()", "var k := p; k := q;"), "done\n"},
                   {"marked",
                    program("R", "new R()", "p.Dispose(); p := move q; p.Dispose();"),
                    "done\n"}}),
        std::string{});
}
