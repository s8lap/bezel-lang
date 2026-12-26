// fix #11471 (§25.2 / §22.5 / §5.1 / §8.4, v0.377): a user `=` / `<>`
// operator whose parameter is declared NULLABLE takes the operand as the
// §5.1 *Nullable conversions* form of the payload — the `{i8, T}` carrier —
// exactly as at a method call with the same parameters.
//
//   §25.2 (v0.377): "Parameters match operands in order — there is no
//   automatic commutation"; the candidate is the operator overload, and
//   §22.5's rule is that the argument is converted to the parameter's
//   declared type by §5.1's rules.
//   §8.4 (v0.377): over a nullable operand, `a = b` and `a <> b` decide the
//   absent cases first, and "only when both operands are present dispatch to
//   the overloaded operator"; "a present operand is read, where the operators
//   dispatch, at its type with nullability stripped".
//   §5.1 (v0.377) *Nullable conversions*: a bare value at a `T?` formal
//   becomes the `{i8, T}` carrier.
//
// BEFORE the fix the null-safe dispatch (`lowerNullSafeRecordEquality`)
// handed the operator the BARE payload where the operator's own function type
// declares the carrier, and the compiler ABORTED with malformed IR ("Call
// parameter type does not match function signature!"). The cure is the ONE
// place that converts a user operator's arguments (`fitUserOperatorArgs`),
// the same helper every other operator call site uses.
//
// Each row asserts the exact stdout: the operator's body READS the operand it
// receives (`a is null` / `a is not null`), so a payload passed in place of
// the carrier — or a carrier in place of the payload — cannot hide.

#include <string>

#include "support/aot_support.hpp"   // runAot, runAotChecked
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own declaration shape: the operator's FIRST parameter is
// declared `Bag?`, so the operator's function type says the carrier.
const char* kBagNullableParam =
    "public record Bag(X: int)\n"
    "  public static method operator =(a: Bag?, b: Array<int>): bool => a is null;\n"
    "  public static method operator <>(a: Bag?, b: Array<int>): bool => a is not null;\n"
    "end Bag;\n";

// The twin: the same parameters, declared on a STATIC METHOD instead of an
// operator. The method path was always right; the operator path must agree.
const char* kBagNullableParamMethod =
    "public record Bag(X: int)\n"
    "  public static method Eq(a: Bag?, b: Array<int>): bool => a is null;\n"
    "  public static method Ne(a: Bag?, b: Array<int>): bool => a is not null;\n"
    "end Bag;\n";

// The other half of the matrix: the parameter declared BARE (`Bag`).
const char* kBagBareParam =
    "public record Bag(X: int)\n"
    "  public static method operator =(a: Bag, b: Array<int>): bool => a is null;\n"
    "  public static method operator <>(a: Bag, b: Array<int>): bool => a is not null;\n"
    "end Bag;\n";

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

// The operator's first parameter is `Bag?` and the operand at the call site
// is `Bag?` too. Before the fix the compiler aborted with malformed IR.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, issue_repro_verbatim) {
    BEZEL_EXPECT_EQ(runOut(program(kBagNullableParam,
        "    using var q: Array<int> := [1, 2];\n"
        "    var b: Bag? := new Bag(2);\n"
        "    Console.WriteLine($\"{b = q} {b <> q}\");\n")),
        std::string("False True\nexit=0"));
}

// ---- the neighbours the issue names ----------------------------------------

// The operator's parameter is `Bag?` and the operand is a NON-NULLABLE Bag:
// one nullability alone is handled (the operand's by §8.4's null-safe
// dispatch). Unchanged by the fix.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, nullable_param_nonnullable_operand) {
    BEZEL_EXPECT_EQ(runOut(program(kBagNullableParam,
        "    using var q: Array<int> := [1, 2];\n"
        "    var b: Bag := new Bag(2);\n"
        "    Console.WriteLine($\"{b = q} {b <> q}\");\n")),
        std::string("False True\nexit=0"));
}

// The operator's parameter is the BARE `Bag` and the operand is `Bag?`:
// the other nullability alone. Unchanged by the fix.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, bare_param_nullable_operand) {
    BEZEL_EXPECT_EQ(runOut(program(kBagBareParam,
        "    using var q: Array<int> := [1, 2];\n"
        "    var b: Bag? := new Bag(2);\n"
        "    Console.WriteLine($\"{b = q} {b <> q}\");\n")),
        std::string("False True\nexit=0"));
}

// The METHOD twin with the same parameters: the same answers, so the operator
// path and the method path agree on what a `Bag?` parameter receives.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, method_twin_same_parameters) {
    BEZEL_EXPECT_EQ(runOut(program(kBagNullableParamMethod,
        "    using var q: Array<int> := [1, 2];\n"
        "    var b: Bag? := new Bag(2);\n"
        "    Console.WriteLine($\"{Bag.Eq(b, q)} {Bag.Ne(b, q)}\");\n")),
        std::string("False True\nexit=0"));
}

// ---- the absent cases (§8.4) ----------------------------------------------

// The operand is ABSENT and the other is present: `=` is false and `<>` is
// true — the absent cases are decided BEFORE the operator is reached, so the
// operator is never called with an absent payload.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, absent_operand_present_other) {
    BEZEL_EXPECT_EQ(runOut(program(kBagNullableParam,
        "    using var q: Array<int> := [1, 2];\n"
        "    var b: Bag? := null;\n"
        "    Console.WriteLine($\"{b = q} {b <> q}\");\n")),
        std::string("False True\nexit=0"));
}

// BOTH operands absent: `null = null` is true and `null <> null` is false.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, both_absent) {
    BEZEL_EXPECT_EQ(runOut(program(kBagNullableParam,
        "    var b: Bag? := null;\n"
        "    var c: Bag? := null;\n"
        "    Console.WriteLine($\"{b = c} {b <> c}\");\n")),
        std::string("True False\nexit=0"));
}

// The absent case on the RIGHT: the operator's SECOND parameter is the
// nullable one this time.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, second_param_nullable) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method operator =(a: Bag, b: Bag?): bool => b is null;\n"
        "  public static method operator <>(a: Bag, b: Bag?): bool => b is not null;\n"
        "  public method Equals(o: Bag): bool => X = o.X;\n"
        "  public override method GetHashCode(): int => X;\n"
        "end Bag;\n",
        "    var b: Bag := new Bag(2);\n"
        "    var c: Bag? := new Bag(3);\n"
        "    Console.WriteLine($\"{b = c} {b <> c}\");\n")),
        std::string("False True\nexit=0"));
}

// ---- the operator is READ: a constant body would not see the argument -----

// The operator's body reads the operand's FIELD (§7.8's force-unwrap reads
// the payload), so a payload passed where the carrier is declared (or the
// reverse) cannot hide behind a constant.
BEZEL_TEST(codegen_user_operator_nullable_param_11471, operator_body_reads_the_operand) {
    BEZEL_EXPECT_EQ(runOut(program(
        "public record Bag(X: int)\n"
        "  public static method operator =(a: Bag?, b: Array<int>): bool => a!.X = b.Count;\n"
        "  public static method operator <>(a: Bag?, b: Array<int>): bool => a!.X <> b.Count;\n"
        "end Bag;\n",
        "    using var q: Array<int> := [1, 2];\n"
        "    var b: Bag? := new Bag(2);\n"
        "    Console.WriteLine($\"{b = q} {b <> q}\");\n")),
        std::string("True False\nexit=0"));
}
