// Regression tests for issue #9675 — a `case` EXPRESSION that RETURNS a
// call-bounded function-typed parameter was accepted by the §28.14 callee-side
// pre-pass, while the `if` spelling of the same program is rejected.
//
// §28.14 (v0.360): a function-typed parameter declared WITHOUT `scoped` is
// CALL-BOUNDED; it "may not be ... returned". §19.2 (v0.360) gives the
// expression-position `case` the if-expression's arm-meet rule, so a `return`
// of the `case` result returns the parameter out of the call exactly as the
// `if` spelling does. The §28.14 walk (`callBoundedSourceOf`) followed the
// `if` (ConditionalExpr) but not the `case` (CaseExpr), so every return-sink,
// alias and arrow-body check that rests on it missed the `case`. Under ASan
// the accepted program leaked the caller's closure cell (199 allocations over
// 200 iterations, measured by the issue).
//
// ORACLE. `runAot`: the program must be REJECTED at compile time with the
// SAME §28.14 return diagnostic the `if` spelling gets. Each row is RED on the
// base (the program compiles there). The `if` spelling is pinned by the
// pre-existing rows in call_bounded_2814_test.cpp (return of a conditional).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// §28.14's return diagnostic, verbatim (the text the `if` spelling gets).
const char* kReturned =
    "parameter `p` is call-bounded; declare it `scoped` to store it "
    "(§28.14, v0.177) — a plain function-typed parameter may be invoked, "
    "bound to locals, and passed to another plain function-typed parameter, "
    "but may not be returned";

void expectReject(const JitResult& r) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kReturned));
}

// The program text around a callee body, with a 200-iteration caller.
std::string withCallee(const std::string& callee) {
    return "module P;\n"
           "import System;\n"
           "public class Program\n" +
           callee +
           "  public static method Main(): int\n"
           "    var t := 0;\n"
           "    for var i in 0 ..< 200 do\n"
           "      var f: () -> int := lambda() => 5;\n"
           "      var r := Pick(i, f);\n"
           "      t := t + r();\n"
           "    end for;\n"
           "    Console.WriteLine(t);\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// §19.2, §28.14, v0.360: the issue's literal repro (parameter in the first arm).
BEZEL_TEST(case_expr_return_call_bounded_9675,
           issue_repro_case_returns_call_bounded_param_rejected_spec_28_14) {
    auto r = runAot(withCallee(
        "  static method Pick(i: int, p: () -> int): () -> int\n"
        "    return (case i mod 2 of 0 => p, _ => lambda() => 11);\n"
        "  end Pick;\n"));
    expectReject(r);
}

// The parameter in the DEFAULT arm, with a guarded arm before it.
BEZEL_TEST(case_expr_return_call_bounded_9675,
           call_bounded_param_in_default_arm_of_guarded_case_rejected_spec_28_14) {
    auto r = runAot(withCallee(
        "  static method Pick(i: int, p: () -> int): () -> int\n"
        "    return (case i of n when n > 100 => lambda() => 11, _ => p);\n"
        "  end Pick;\n"));
    expectReject(r);
}

// A `case` nested inside an `if` arm.
BEZEL_TEST(case_expr_return_call_bounded_9675,
           call_bounded_param_in_case_nested_in_if_arm_rejected_spec_28_14) {
    auto r = runAot(withCallee(
        "  static method Pick(i: int, p: () -> int): () -> int\n"
        "    return (if i > 5 then (case i of 7 => p, _ => lambda() => 3) "
        "else lambda() => 11);\n"
        "  end Pick;\n"));
    expectReject(r);
}

// The arrow-body spelling `=> case ...` (the expression body is an implicit
// return, §27.3).
BEZEL_TEST(case_expr_return_call_bounded_9675,
           arrow_body_case_returns_call_bounded_param_rejected_spec_28_14) {
    auto r = runAot(withCallee(
        "  static method Pick(i: int, p: () -> int): () -> int =>\n"
        "    (case i mod 2 of 0 => p, _ => lambda() => 11);\n"));
    expectReject(r);
}

// A lambda body that returns the `case`: the lambda's OWN plain parameter is
// call-bounded (#1432), so returning it through the `case` escapes it.
BEZEL_TEST(case_expr_return_call_bounded_9675,
           lambda_body_case_returns_own_call_bounded_param_rejected_spec_28_14) {
    auto r = runAot(
        "module P;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var pick := lambda(i: int, p: () -> int) => "
        "(case i mod 2 of 0 => p, _ => lambda() => 11);\n"
        "    Console.WriteLine(1);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectReject(r);
}
