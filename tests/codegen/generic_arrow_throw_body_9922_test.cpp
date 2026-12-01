// Regression tests for issue #9922: an EXPRESSION-bodied (arrow) GENERIC
// method whose body is a `throw` expression failed IR verification when
// called ("Terminator found in the middle of a basic block").
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §31.2 (v0.361): `throw` is an expression and may be a method's
//     arrow body; it never yields a value, the caller sees the exception.
//   * spec §22.2 (v0.361): `=> expression` replaces the block.
//
// THE DEFECT: the arrow body is inlined into its caller by
// `emitInlineGenericMethod`; the inlined `throw` terminated the block and the
// caller kept emitting into it. The non-generic twin compiled.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

std::string prog(const std::string& use) {
    return std::string(
        "module P;\n"
        "public class Program\n"
        "  public static method Bad<T>(k: T): string => throw new InvalidOperationException(\"x\");\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try\n") + use +
        "      catch\n"
        "        InvalidOperationException => do acc := acc + 1; end,\n"
        "      end try;\n"
        "    end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

BEZEL_TEST(codegen_generic_arrow_throw_body_9922, value_use_issue_repro) {
    // per §31.2, §22.2 (v0.361): the #9922 repro
    auto r = runAot(prog("        acc := acc + Bad<int>(1).Length;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}

BEZEL_TEST(codegen_generic_arrow_throw_body_9922, statement_use) {
    // per §31.2, §22.2 (v0.361): the statement spelling of the repro
    auto r = runAot(prog("        Bad<int>(1);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}
