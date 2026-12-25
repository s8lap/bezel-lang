// Spec-derived regression test for issue #11445.
//
// §17.14 *Constant expressions*, §20 *The `if` Expression*, §22.5 *Optional
// parameters and named arguments*, §22.12 *Static members and constants*,
// §5.1 *Implicit conversions*, §15.1 *Inline arrays*, v0.377.
//
// THE RULE. §17.14 (spec v0.377), verbatim:
//
//   "the `if` expression `(if c then a else b)` (§20) whose condition and both
//   branches are constant expressions"
//
// and §17.14's *Evaluation* paragraph:
//
//   "A constant expression is evaluated at compile time under the same
//   semantics the expression has at run time — §6.1's checked integer
//   arithmetic, … §20's and the boolean operators' short-circuiting (an
//   operand that would not be evaluated at run time is not evaluated at
//   compile time and contributes no fault). An evaluation fault — integer or
//   `decimal` overflow, division or `mod` by zero, a shift count outside the
//   §6.5 domain — is a compile error at the constant expression, never a
//   deferred runtime fault: `const B := 2147483647 + 1;`, `const D := 5 / 0;`,
//   and `const F := 1 << 64;` are rejected where they are written."
//
// §20's *Evaluation* decides WHICH branch the compile-time evaluation
// follows: "Conditions are evaluated in textual order; the first `true`
// condition selects its branch, the `else` branch is selected when none
// holds, and only the selected branch is evaluated."
//
// THE DEFECT. The `if` expression was not FOLDED at compile time, so:
//
//   * the constant-evaluation fault in the SELECTED branch was never
//     reported — `const C: int := (if true then 5 / 0 else 1);` compiled
//     clean and died at RUN time with "Unhandled exception:
//     System.DivideByZeroException" (exit 70), where the same initializer
//     WITHOUT the `if` was a compile error;
//   * the constant had no compile-time VALUE — its inline-array size did not
//     fold (the size stayed -1 and codegen emitted MALFORMED IR, "Invalid
//     indices for GEP pointer type!"), and §5.1's constant narrowing refused
//     the reference;
//   * the fault in the UNTAKEN branch WAS reported — `const C: int := (if true
//     then 0 else 1 << 64);` was refused for a shift the compile-time
//     evaluation never performs.
//
// ONE DECISION. §20's question — "which branch does the compile-time
// evaluation follow?" — is answered by ONE folder: the TYPED one
// (`ExprTC::foldBoolConstTC`, and its comparison arm
// `ExprTC::foldComparisonTC`). It decides a boolean literal, a `not`, an
// `and`/`or`, a comparison over constants of any type (an integer, a `long`,
// a `char`, a `string`, a `bool`, an enum member, a local or class `const`, an
// imported `const`), a `bool` `const` reference, and a nested `if`. The
// shared folder (`sema::foldIntConst`, `sema::containsConstDivByZero`) ASKS
// that folder for the decision — it never decides the condition itself — so
// the branch a constant FOLDS to and the branch the fault probe REPORTS on
// are the same branch, and the two cannot disagree.
//
// MEASURED on the base (r49-batch56p @ bcb83b387, build/bezelc, AOT): the
// four refusal rows below compiled clean and died at run time with exit 70,
// and the four value rows below were refused or emitted malformed IR.
//
// NOT A ROW: the ENUM MEMBER's value (§10.2). Fix #11351 already evaluates
// it — the expression pass's own typed evaluator (`ExprTC::computeEnumValues`
// → `evaluateEnumConstant`) reads an enum member's value as it reads a class
// `const`'s initializer, and reports its evaluation fault there ("enum member
// `A` initializer contains a division or modulo by zero — an evaluation fault
// is a compile error at the constant expression, never a deferred runtime
// fault (§17.14)"). MEASURED on this base: `A := (if true then 5 / 0 else
// 1)` is REFUSED. A row would therefore be green on the base and would pin
// nothing; the case lives in the producer's probe directory under
// `corpus-candidates/` (`s17_14_11445_enum_member_selected_divzero`).
//
// NOT A ROW: the untaken branch's DIVISION — `(if true then 5 else 5 / 0)`,
// which the base ACCEPTED and which prints 5 — and its admitting twins (the
// same shape with a `const bool` condition, with a `string` comparison, and at
// the class-`const` site). They are green on the base (the base's probe did
// not see the branches at all), so a gtest row would pin nothing. They are
// controls that a spec sentence decides, and they live in the producer's probe
// directory under `corpus-candidates/` (`s17_14_11445_untaken_branch_divzero`,
// `s17_14_11445_bool_const_condition_untaken_divzero`,
// `s17_14_11445_string_condition_untaken_divzero`,
// `s17_14_11445_class_const_selected_divzero`).
//
// All rows are on the `runAot` oracle (the in-process JIT harness is
// deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §17.14 evaluation-fault refusal — the compiler's own wording. The
// cited section is the one the refusing SITE cites: the local `const` site
// cites §17.14 and the default-value site cites its own (§22.5).
void expectConstFaultRefused(const JitResult& r, const char* citedSection) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "contains a division or modulo by zero"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, citedSection));
}

// THE ISSUE'S REPRO — a LOCAL `const` whose initializer is an `if`
// expression whose SELECTED branch divides by zero.
std::string localSelectedBranchProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    const C: int := (if true then 5 / 0 else 1);\n"
        "    Console.WriteLine(C);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// A NESTED `if` expression — the fault is in the inner expression's
// selected branch.
std::string nestedSelectedBranchProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    const C: int := (if true then (if true then 5 / 0 else 1) else 2);\n"
        "    Console.WriteLine(C);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The same at a DEFAULT PARAMETER VALUE (§22.5's *Permitted default-value
// expressions* admits "a literal, constant, or `default(T)`").
std::string defaultValueProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Take(x: int := (if true then 5 / 0 else 6)): int\n"
        "    Console.WriteLine(x);\n"
        "    return 0;\n"
        "  end Take;\n"
        "  public static method Main(): int\n"
        "    return Take();\n"
        "  end Main;\n"
        "end Program;\n";
}

// The CONDITION's own fault — the condition IS evaluated, so its fault is
// the constant expression's fault (§20: "Conditions are evaluated in textual
// order"; §17.14's Evaluation: an operand that "would not be evaluated at
// run time … contributes no fault" — so an operand that IS evaluated does).
std::string conditionProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    const C: int := (if 5 / 0 = 0 then 1 else 2);\n"
        "    Console.WriteLine(C);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The SHIFT-domain fault in the UNTAKEN branch is not the constant
// expression's fault either — the constant folds to 0. On the base this
// program was REFUSED ("shift count 64 is outside the domain `0..31`"),
// although the compile-time evaluation never performs that shift.
std::string untakenShiftProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    const C: int := (if true then 0 else 1 << 64);\n"
        "    Console.WriteLine(C);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The `if` expression's VALUE is a compile-time constant — the inline-array
// size it drives must fold. On the base the size did not fold (it stayed
// -1) and codegen emitted MALFORMED IR ("Invalid indices for GEP pointer
// type!", "IR verification failed").
std::string arraySizeProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    const C: int := (if true then 5 else 6);\n"
        "    var a: [C]int := [1, 2, 3, 4, 5];\n"
        "    Console.WriteLine(a[0]);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The same value narrows under §5.1's constant narrowing. On the base the
// reference was refused ("the initializer for `b` has a type that is not
// implicitly convertible to the target type (§5.1)").
std::string narrowingProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    const C: int := (if true then 5 else 6);\n"
        "    var b: byte := C;\n"
        "    Console.WriteLine(b);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The CLASS-level `const` (§22.12) carries the same VALUE — an `if`
// expression's value is a constant value, so the reference narrows under
// §5.1. On the base the class const's value did not fold and the reference
// was refused.
std::string classConstNarrowingProgram() {
    return
        "module M;\n"
        "import System;\n"
        "public class K\n"
        "  public const C: int := (if true then 5 else 6);\n"
        "end K;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var b: byte := K.C;\n"
        "    Console.WriteLine(b);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// THE ISSUE'S REPRO. The `if` expression's SELECTED branch divides by zero:
// §17.14's Evaluation makes the fault a compile error at the constant
// expression.
BEZEL_TEST(constexpr_if_expression_11445,
           a_local_const_whose_if_expression_divides_by_zero_in_the_selected_branch_is_refused) {
    expectConstFaultRefused(runAot(localSelectedBranchProgram()), "§17.14");
}

// A NESTED `if` expression.
BEZEL_TEST(constexpr_if_expression_11445,
           a_nested_if_expression_whose_selected_branch_divides_by_zero_is_refused) {
    expectConstFaultRefused(runAot(nestedSelectedBranchProgram()), "§17.14");
}

// The same at a DEFAULT PARAMETER VALUE (§22.5).
BEZEL_TEST(constexpr_if_expression_11445,
           a_default_parameter_value_whose_if_expression_divides_by_zero_is_refused) {
    expectConstFaultRefused(runAot(defaultValueProgram()), "§22.5");
}

// The ENUM MEMBER's value (§10.2) is NOT a row here: fix #11351 already
// evaluates it, through the expression pass's own typed evaluator
// (`ExprTC::computeEnumValues` → `evaluateEnumConstant`), and reports its
// evaluation fault there — so the row would be green on this base and would
// pin nothing. It is the producer's corpus candidate
// (`s17_14_11445_enum_member_selected_divzero`).

// The CONDITION's own fault — the condition is evaluated.
BEZEL_TEST(constexpr_if_expression_11445,
           an_if_expression_whose_condition_divides_by_zero_is_refused) {
    expectConstFaultRefused(runAot(conditionProgram()), "§17.14");
}

// The SHIFT-domain fault in the UNTAKEN branch is not the constant
// expression's fault either — the constant folds to 0.
BEZEL_TEST(constexpr_if_expression_11445,
           an_if_expression_whose_untaken_branch_shifts_out_of_domain_folds_to_the_selected_branch) {
    const JitResult r = runAot(untakenShiftProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "0\n");
}

// A `double` division (§6.3) and an operand that `and` skips (§17.14) carry no
// fault in a CONDITION. Red on the base for the shift in the untaken branch.
BEZEL_TEST(constexpr_if_expression_11445,
           a_condition_with_a_double_division_or_a_skipped_operand_has_no_fault) {
    const JitResult r = runAot(R"(module M;
import System;
class P
  static method F(b: int := (if false and 1 / 0 = 1 then 2 else 3)): int => b;
  static method G(b: int := (if 1.0 / 0.5 > 1.0 then 1 << 3 else 1 << 64)): int => b;
  public static method Main(): int
    Console.WriteLine(F() + G());
    return 0;
  end Main;
end P;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "11\n");
}

// The `if` expression's VALUE is a compile-time constant — the inline-array
// size it drives folds, so the program compiles and runs.
BEZEL_TEST(constexpr_if_expression_11445,
           a_const_initialized_by_an_if_expression_serves_an_inline_array_size) {
    const JitResult r = runAot(arraySizeProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1\n");
}

// The same value narrows under §5.1's constant narrowing.
BEZEL_TEST(constexpr_if_expression_11445,
           a_const_initialized_by_an_if_expression_narrows_to_a_smaller_integer_type) {
    const JitResult r = runAot(narrowingProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}

// The CLASS-level `const` (§22.12) carries the same value.
BEZEL_TEST(constexpr_if_expression_11445,
           a_class_const_initialized_by_an_if_expression_narrows_to_a_smaller_integer_type) {
    const JitResult r = runAot(classConstNarrowingProgram());
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5\n");
}
