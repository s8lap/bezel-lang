// Regression tests for issue #9912: a named `string` local passed as an
// argument to a GENERIC method leaked once per call (arrow or block body).
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.9 (v0.361): a `string` argument is a borrow; the caller keeps
//     its own reference and releases it at scope end.
//   * spec §27.5 (v0.361): runtime-managed values are released exactly once.
//   * spec §14.1 (v0.361): a generic method is an ordinary method per
//     instantiation.
//
// THE DEFECT: StringEscapeWalker::walkCallArgs treated every argument of a
// generic method (other than a bare-`T` result, #5300) as an escape, so the
// local's scope-end release never armed. The fix admits a generic method with
// a scalar-primitive result for a concrete `string` formal.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;

namespace {

void expectNoLeak(const std::string& method, const std::string& out) {
    const std::string program =
        "module M;\n"
        "class Program\n"
        "  " + method + "\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + Get<int>(p, 1);\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

}  // namespace

BEZEL_TEST(codegen_generic_scalar_method_named_string_arg_9912,
           arrow_body_issue_repro) {
    // per §28.9, §27.5 (v0.361): the #9912 repro
    expectNoLeak("public static method Get<T>(s: string, t: T): int => s.Length;",
                 "690\n");
}

BEZEL_TEST(codegen_generic_scalar_method_named_string_arg_9912,
           block_body_twin) {
    // per §28.9, §27.5 (v0.361): the block-bodied twin
    expectNoLeak("public static method Get<T>(s: string, t: T): int\n"
                 "    return s.Length;\n"
                 "  end Get;",
                 "690\n");
}
