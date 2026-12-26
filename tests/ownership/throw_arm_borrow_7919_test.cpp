// Issue #7919 — a `throw` whose operand chooses between two owned locals transferred
// neither: the runtime and the local's owner both disposed the exception.
//
// §31.1: the operand of `throw` is an owned value; a borrow is refused. §37.8: a
// name in an arm of a conditional is a borrow without its `move`.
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

std::string thrown(const std::string& decl, const std::string& operand) {
    return program("try C.T(true); catch var e: Exception => "
                   "Console.WriteLine(e.Message), end;",
                   "public class C public static method T(b: bool): () " + decl +
                       " c := new Exception(\"a\"); " + decl +
                       " d := new Exception(\"b\"); throw " + operand +
                       "; end T; end C;");
}

}  // namespace

BEZEL_TEST(throw_arm_borrow_7919, borrowed_arm_is_refused_spec_31_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"if", thrown("var", "(if b then c else d)")},
                    {"case", thrown("var", "(case b of true => c, _ => d)")},
                    {"using locals", thrown("using var", "(if b then c else d)")}},
                   "the thrown value must be an OWNED exception"),
        std::string{});
}
