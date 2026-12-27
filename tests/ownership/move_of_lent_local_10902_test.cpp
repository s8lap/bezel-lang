// Follow-up of #10902 — a local that a getter lent was moved, and two owners disposed it.
//
// §38.1: "the marker on a borrow" is a spelling error. A getter lends (§23.5), and a join
// with a lent arm is a borrow (§36.4).
#include <string>
#include <utility>
#include <vector>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::wrongRuns;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System.Collections.Generic;
public class Q
  public N: int := 7;
  destructor N := -9; end destructor;
end Q;
public interface Has
  property L: Q get; end L;
end Has;
public class H : Has
  public owned F: Q? := new Q();
  public property L: Q => F!;
  public property Name: string => "abc";
end H;
public class Program
  static method Make(): owned Q => new Q();
  static method Run(h: H, i: Has, c: bool)
    )" + body + R"(
  end Run;
  public static method Main()
    using var h := new H();
    for var n in 0..<50 do Run(h, h, n mod 2 = 0); end;
    Console.WriteLine(h.F!.N);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(move_of_lent_local_10902, marker_on_a_lent_value_is_refused_spec_38_1) {
    std::vector<std::pair<std::string, std::string>> programs;
    for (const std::string value :
         {"h.L", "i.L", "(h.L as Q)!", "(var t := 1; h.L)", "(if c then h.L else h.F!)",
          "(case c of true => h.L, _ => h.F!)"})
        programs.push_back(
            {value, program("var b := " + value + "; var z := move b; z.Dispose();")});
    programs.push_back(
        {"assigned", program("var b: Q? := null; b := h.L; using var z := move b;")});
    programs.push_back({"alias", program("var b := h.L; var a := b; using var z := move a;")});
    BEZEL_EXPECT_EQ(notRefused(programs, "`move` is not admitted on a borrow"), std::string{});
}

// Green on the base. An answer from the name of the position alone would refuse these.
BEZEL_TEST(move_of_lent_local_10902, marker_on_an_owned_value_is_kept_spec_38_1) {
    std::vector<bezel::test::AcceptedProgram> programs;
    for (const std::string body :
         {"var a := new Q(); var b := (if c then move a else Make()); var z := move b; "
          "z.Dispose();",
          "var a := new Q(); var b := (var t := 1; move a); var z := move b; z.Dispose();",
          "var b := (move h.F)!; h.F := new Q(); var z := move b; z.Dispose();",
          "var s := h.Name; var z := move s; h.F!.N := z.Length + 4;"})
        programs.push_back({body, program(body), "7\n"});
    BEZEL_EXPECT_EQ(wrongRuns(programs), std::string{});
}
