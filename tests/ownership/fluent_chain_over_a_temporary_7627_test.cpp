// Issue #7627 — `var b := new StringBuilder("a").Append("x");` was accepted and nobody
// disposed the builder.
//
// §37.3: "When a chain originates from a `new` expression or another owned producer ... bound
// to a `var`, stored, returned, or passed to an `owned` parameter it is rejected as a borrow
// of a temporary". The user-class form was refused (#8033), the built-in builder was not.
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& member = "") {
    return R"(module M;
import System.Text;
public class Program
  static method Make(): owned StringBuilder => new StringBuilder("m");
  )" + member + R"(
  public static method Main()
    )" + body + R"(
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(fluent_chain_over_a_temporary_7627, binding_and_return_are_refused_spec_37_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"var", program("var b := new StringBuilder(\"a\").Append(\"x\"); "
                             "Console.WriteLine(b.Length);")},
             {"using var", program("using var b := new StringBuilder(\"a\").Append(\"x\"); "
                                   "Console.WriteLine(b.Length);")},
             {"owned call", program("var b := Make().Append(\"x\"); Console.WriteLine(b.Length);")},
             {"assignment", program("var b: StringBuilder? := null; b := "
                                    "Make().Append(\"x\").Append(\"y\"); "
                                    "Console.WriteLine(b!.Length);")},
             {"return", program("using var b := Two(); Console.WriteLine(b.Length);",
                                "static method Two(): owned StringBuilder return new "
                                "StringBuilder(\"a\").Append(\"x\"); end Two;")},
             {"arrow", program("using var b := Two(); Console.WriteLine(b.Length);",
                               "static method Two(): owned StringBuilder => new "
                               "StringBuilder(\"a\").Append(\"x\");")}},
            "over an unbound owned temporary receiver is a borrow"),
        std::string());
}
