// Issue #7652 — `b ??= a` left `b` without the source `a`, so `a` was moved or
// disposed while `b` lent it.
//
// §7.7: `x ??= y` is `x := y` when `x` is null. §39.4: a source may not be consumed
// while a borrow of it is live.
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

const std::string drain =
    "public class S public static method Drain(owned r: R): () end Drain; end S;";

}  // namespace

BEZEL_TEST(null_coalescing_assignment_borrow_7652,
           source_of_the_stored_borrow_is_frozen_spec_39_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"moved",
              program("var a := new R(1); var b: R? := null; b ??= a; "
                      "S.Drain(move a); Console.WriteLine(b!.N);", drain)}},
            "cannot consume `a` here: the borrow held by `b` is still live"),
        std::string{});
}
