// Issue #11450 — a method reference over a field, `x.F.M`, lent nothing, so it was
// called after `x` and its field were disposed.
//
// §27.6: a bound method reference captures its receiver. §36.3: a value read out of
// `x` borrows `x`; §39.3: a use after the source's disposal is an error.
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

const std::string box =
    "public class Box public owned B: R := new R(3); end Box;";

}  // namespace

BEZEL_TEST(method_reference_receiver_borrow_11450,
           reference_over_a_field_is_refused_after_the_disposal_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owned field",
              program("var b := new Box(); var f := b.B.Get; b.Dispose(); "
                      "Console.WriteLine(f());", box)},
             {"result of a borrowing call",
              program("var b := new R(3); var f := b.Me().Get; b.Dispose(); "
                      "Console.WriteLine(f());")}},
            "use of `f` after a dominating explicit Dispose() of `b`"),
        std::string{});
}
