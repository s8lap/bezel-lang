// Issues #10909 and #10908 — a name that a pattern or a `catch` arm binds to the
// whole value lent nothing, so a borrow of it outlived the value.
//
// §20.2: a type pattern names the matched value and takes nothing. §31.1: a caught
// exception is a borrow whose lifetime is the arm's body.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public method Get(): int => N;
  public method Me(): R => this;
  destructor N := -9; end destructor;
end R;
)" + members + R"(
public class Program
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

const std::string members =
    "extension Exception public property Me: Exception => this; end;";

}  // namespace

BEZEL_TEST(pattern_binding_borrow_10909,
           matched_value_is_refused_past_its_owner_spec_20_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"case statement",
              program("var k: R? := null; do using var x := new R(7); case x of "
                      "var m: R => do k := m; end, end case; end; "
                      "Console.WriteLine(k!.N);")}},
            "would outlive its source `x`"),
        std::string{});
}

BEZEL_TEST(pattern_binding_borrow_10909,
           value_read_out_of_a_caught_exception_is_refused_past_the_arm_spec_31_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"extension property",
              program("var k: Exception? := null; try throw new "
                      "InvalidOperationException(\"x\"); catch var e: Exception => "
                      "do k := e.Me; end, end; Console.WriteLine(k!.Message);", members)}},
            "caught exception `e` may not be assigned to `k`"),
        std::string{});
}
