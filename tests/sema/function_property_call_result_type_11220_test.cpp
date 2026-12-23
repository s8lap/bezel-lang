// fix #11220 (§27.1 / §23.1 / §5.1, v0.376): a call through a function-typed
// property got no type from sema, so nothing checked a use of its result:
// with `property F: (int) -> string`, `var a: int := n.F(1);` compiled and
// printed an address. The value rows are in
// tests/codegen/function_property_call_result_type_11220_test.cpp.
//
// §5.1: a `string` does not convert to `int`.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// `body` is on line 9.
JitResult compileMain(const std::string& body) {
    return runAot("module M;\n"
                  "import System;\n"
                  "public record Rec(S: string, N: int);\n"
                  "public class N\n"
                  "  public property F: (int) -> string := lambda(i: int): string => \"abc\";\n"
                  "  public property R: () -> Rec := lambda(): Rec => new Rec(\"z\", 4);\n"
                  "end N;\n"
                  "public class P public static method Main(): int using var n := new N();\n" +
                  body + "\n" +
                  "return 0; end Main; end P;\n");
}

}  // namespace

// Base: accepted, and an address is printed.
BEZEL_TEST(function_property_call_result_type_11220,
           string_result_at_int_local_refused_spec_5_1) {
    const JitResult r =
        compileMain("var a: int := n.F(1); Console.WriteLine(a);");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ":9:15: the initializer for `a` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
}

// Base: accepted, with an internal warning, and an empty line is printed.
BEZEL_TEST(function_property_call_result_type_11220,
           unknown_member_of_result_refused_spec_27_1) {
    const JitResult r = compileMain("Console.WriteLine(n.R().Zed);");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ":9:19: no member `Zed` on type `Rec`"));
}
