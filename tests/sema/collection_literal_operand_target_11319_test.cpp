// fix #11319 (§15.4, §8.4, §22.6, v0.377): a collection literal that is an
// operand and gets no target type.
//
// §15.4: a literal is well-typed "only in a context that provides the target
// type". An operand of "=" is one only through an operator's parameter (§25) or
// the parameter of the "Equals" that "=" invokes (§8.4). Before the fix the
// other programs compiled, and the comparison emitted nothing.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string program(const std::string& decls, const std::string& body) {
    return "module M11319; import System; import System.Collections.Generic; " +
           decls +
           " public class Program public static method Main(): int " + body +
           " return 0; end Main; end Program;";
}

int countOf(const JitResult& r, const std::string& text) {
    int n = 0;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(text) != std::string::npos) ++n;
    return n;
}

constexpr const char* kNoTarget =
    "collection literal has no determinable target type as an operand of";

void expectNoTarget(const std::string& decls, const std::string& body) {
    const JitResult r = runAot(program(decls, body));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_EQ(countOf(r, kNoTarget), 1);
}

std::string compare(const std::string& left, const std::string& op,
                    const std::string& right) {
    return "if " + left + " " + op + " " + right +
           " then Console.WriteLine(\"eq\"); end if;";
}

}  // namespace

// The issue's second program, and "<>" and the literal on the left.
BEZEL_TEST(collection_literal_operand_target_11319,
           array_beside_a_literal_is_refused_spec_15_4) {
    const std::string decl = "using var x: Array<int> := [4, 1, 2]; ";
    expectNoTarget("", decl + compare("x", "=", "[4, 1, 2]"));
    expectNoTarget("", decl + compare("x", "<>", "[4, 1, 2]"));
    expectNoTarget("", decl + compare("[4, 1, 2]", "=", "x"));
}

BEZEL_TEST(collection_literal_operand_target_11319,
           operand_without_a_collection_equals_is_refused_spec_8_4) {
    expectNoTarget("", "var n := 1; " + compare("n", "=", "[1]"));
    expectNoTarget("", "var s := \"a\"; " + compare("s", "=", "[\"a\"]"));
    expectNoTarget("public record P(X: int) end P; ",
                   "var p := new P(1); " + compare("p", "=", "[1]"));
    expectNoTarget("", compare("[1]", "=", "[1]"));
}

// §5.1: a constant outside the parameter's range does not convert, so the
// operator does not apply.
BEZEL_TEST(collection_literal_operand_target_11319,
           element_outside_the_parameter_range_is_refused_spec_5_1) {
    expectNoTarget(
        "public record Bag(X: int) "
        "public static method operator =(a: Bag, b: Array<byte>): bool => true; "
        "public static method operator <>(a: Bag, b: Array<byte>): bool => "
        "false; end Bag; ",
        "var b := new Bag(1); " + compare("b", "=", "[1, 300]"));
}

// §22.6: no candidate is better for the empty literal. The ambiguity is the
// only error, and its advice names the literal.
BEZEL_TEST(collection_literal_operand_target_11319,
           ambiguous_operator_is_reported_once_spec_22_6) {
    const JitResult r = runAot(program(
        "public record Bag(X: int) "
        "public static method operator =(a: Bag, b: Array<int>): bool => true; "
        "public static method operator =(a: Bag, b: Array<string>): bool => "
        "true; "
        "public static method operator <>(a: Bag, b: Array<int>): bool => "
        "false; "
        "public static method operator <>(a: Bag, b: Array<string>): bool => "
        "false; end Bag; ",
        "var b := new Bag(1); " + compare("b", "=", "[]")));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_EQ(countOf(r, "ambiguous operator"), 1);
    BEZEL_EXPECT_EQ(countOf(r, "bind the collection literal to a local of the "
                               "intended type and use the local"), 1);
    BEZEL_EXPECT_EQ(countOf(r, kNoTarget), 0);
}

// CONTROL (green on the base): §8.4 "a = b invokes a.Equals(b)", and this
// "Equals" takes the collection, so the literal has a target type. Red under a
// fix that refuses every literal without an operator overload.
BEZEL_TEST(collection_literal_operand_target_11319,
           control_class_with_a_collection_equals_is_accepted_spec_8_4) {
    const JitResult r = runAot(program(
        "public class Box public method Equals(o: Array<int>): bool => true; "
        "end Box; ",
        "using var b := new Box(); " + compare("b", "=", "[1, 2]") +
            " Console.WriteLine(\"end\");"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
}
