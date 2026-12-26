// fix #11475 (§25.2 *Restrictions and resolution*, §22.6, §15.1.2, v0.377):
// an operator overload whose parameter is an INLINE ARRAY was never a
// candidate, so the call was refused with "operator `+` is not defined for
// type `Bag` with these operands" — where the METHOD twin with the same
// parameter type was accepted.
//
//   §25.2 (v0.377): "For `a <op> b` on non-primitive operands, the candidate
//   set is the union of the `operator <op>` overloads declared on the static
//   types of both operands …" — with no exclusion of a parameter that is an
//   inline array; "Parameters match operands in order" is §22.6's rule.
//   §15.1.2 (v0.377) makes an inline array an ordinary value type, so the
//   operator's parameter `b: [2]string` is declared on `Bag`, the static type
//   of the left operand.
//   §22.6 (v0.377) is the rule the METHOD path applies — and the method path
//   accepted the same call all along.
//
// The cure is where the operator path differs from the method path: the
// operator path's candidate grader (`ExprTC::quality`) had arms for a NAMED
// and a PRIMITIVE parameter kind only, so any other kind of parameter made
// the candidate inapplicable. The uncovered kinds (an INLINE ARRAY, a
// FUNCTION type) are now graded by the METHOD path's own argument grader
// (`gradeArgumentCell`) — the same grader a call with the same parameter
// uses.
//
// Each row asserts the exact stdout: the operator's body READS the operand
// it receives (`b[0].Length`, `b[0]`, `b(a.X)`), so a parameter that never
// reached the operator cannot hide behind a constant.

#include <string>

#include "support/aot_support.hpp"   // runAot, runAotChecked
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& decls, const std::string& mainBody) {
    return std::string("module M;\n") + "import System;\n" +
           "import System.Collections.Generic;\n" + decls +
           "public class Program\n"
           "  public static method Main(): int\n" + mainBody +
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

std::string runOut(const std::string& src) {
    auto r = runAotChecked(src);
    if (!r.ran) {
        std::string s = "DID NOT RUN:";
        for (const auto& d : r.diagnostics.diagnostics())
            if (d.severity == bezel::Severity::Error) s += " | " + d.message;
        return s;
    }
    return r.stdoutText + "exit=" + std::to_string(r.exitCode);
}

}  // namespace

// ---- the issue's own repro, verbatim ---------------------------------------

// The operator's SECOND parameter is an inline array and the operand at the
// call site is an inline array of the same shape. Before the fix the call
// was refused; the operator's body answers `b[0].Length` — 1.
BEZEL_TEST(codegen_user_operator_inline_array_param_11475, issue_repro_verbatim) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method operator +(a: Bag, b: [2]string): int => b[0].Length;\n"
        "end Bag;\n",
        "    var b := new Bag(1);\n"
        "    var q: [2]string := [\"p\", \"q\"];\n"
        "    var r := b + q;\n"
        "    Console.WriteLine(r.ToString());\n")),
        std::string("1\nexit=0"));
}

// The same shape with an INT element type: the element type is the
// parameter's, and the operator reads it — 7.
BEZEL_TEST(codegen_user_operator_inline_array_param_11475, inline_array_of_int) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method operator +(a: Bag, b: [2]int): int => b[0];\n"
        "end Bag;\n",
        "    var b := new Bag(1);\n"
        "    var q: [2]int := [7, 8];\n"
        "    var r := b + q;\n"
        "    Console.WriteLine(r.ToString());\n")),
        std::string("7\nexit=0"));
}

// The other uncovered parameter kind: a FUNCTION type. The operator calls it
// — 2.
BEZEL_TEST(codegen_user_operator_inline_array_param_11475, function_typed_parameter) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method operator +(a: Bag, b: (int) -> int): int => b(a.X);\n"
        "end Bag;\n",
        "    var b := new Bag(1);\n"
        "    var g := lambda(x: int): int => x + 1;\n"
        "    var r := b + g;\n"
        "    Console.WriteLine(r.ToString());\n")),
        std::string("2\nexit=0"));
}

// A type that declares SEVERAL overloads of the token: the one whose
// parameters match the operands IN ORDER is the one called (§22.6). The
// inline-array overload answers 1; the other answers 100 — so picking the
// wrong declaration would answer 100.
BEZEL_TEST(codegen_user_operator_inline_array_param_11475, overload_picked_in_order) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method operator +(a: Bag, b: [2]string): int => b[0].Length;\n"
        "  public static method operator +(a: Bag, b: int): int => 100;\n"
        "end Bag;\n",
        "    var b := new Bag(1);\n"
        "    var q: [2]string := [\"p\", \"q\"];\n"
        "    Console.WriteLine((b + q).ToString());\n"
        "    Console.WriteLine((b + 7).ToString());\n")),
        std::string("1\n100\nexit=0"));
}

// ---- controls (green before the fix) ---------------------------------------

// The METHOD twin with the same parameter type: the method path was always
// right, and the operator path must now agree with it.
BEZEL_TEST(codegen_user_operator_inline_array_param_11475, method_twin_same_parameter) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method P(a: Bag, b: [2]string): int => b[0].Length;\n"
        "end Bag;\n",
        "    var b := new Bag(1);\n"
        "    var q: [2]string := [\"p\", \"q\"];\n"
        "    Console.WriteLine(Bag.P(b, q).ToString());\n")),
        std::string("1\nexit=0"));
}

// The operator called with a COLLECTION LITERAL: §15.4 types the literal
// against the parameter it reaches, and that path already worked — the
// control says the fix did not change it.
BEZEL_TEST(codegen_user_operator_inline_array_param_11475, collection_literal_operand) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method operator +(a: Bag, b: [2]string): int => b[0].Length;\n"
        "end Bag;\n",
        "    var b := new Bag(1);\n"
        "    var r := b + [\"p\", \"q\"];\n"
        "    Console.WriteLine(r.ToString());\n")),
        std::string("1\nexit=0"));
}
