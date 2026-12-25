// fix #11319 (§15.4, §25, §25.2, §22.6, §14.5, v0.377): a collection literal
// that is an operand of a user operator.
//
// §25: an operator is a "public static" method, and §15.4 types a literal
// against "the parameter type of a method call". So the literal is built at the
// type of the operator's parameter, and its elements select the overload and
// convert as the elements of a literal argument do.
//
// Before the fix the literal had no type there: "=" was accepted and emitted
// nothing, and every other operator was reported as not defined.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& decls, const std::string& body) {
    return "module M11319; import System; import System.Collections.Generic; " +
           decls +
           " public class Program public static method Main(): int " + body +
           " return 0; end Main; end Program;";
}

// "Bag" with "=" and "<>" against "right": equal when the counts agree.
std::string bag(const std::string& right) {
    return "public record Bag(X: int) "
           "public static method operator =(a: Bag, b: " + right +
           "): bool => b.Count = a.X; "
           "public static method operator <>(a: Bag, b: " + right +
           "): bool => b.Count <> a.X; end Bag; ";
}

void expectPrints(const std::string& source, const std::string& out) {
    const JitResult r = runAot(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

void expectChecked(const std::string& source, const std::string& out) {
    const JitResult r = runAotChecked(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

BEZEL_TEST(collection_literal_operator_operand_11319,
           equality_operator_receives_the_literal_spec_25_2) {
    expectPrints(
        program(bag("Array<int>"),
                "var b := new Bag(2); "
                "Console.WriteLine(b = [5, 6]); Console.WriteLine(b = [5]); "
                "Console.WriteLine(b <> [5, 6]); Console.WriteLine(b <> []);"),
        "True\nFalse\nFalse\nTrue\n");
}

BEZEL_TEST(collection_literal_operator_operand_11319,
           literal_is_built_at_either_operand_and_each_kind_spec_15_4) {
    expectPrints(
        program("public record Bag(X: int) "
                "public static method operator +(a: Bag, b: Array<int>): int => "
                "b[0]; "
                "public static method operator -(a: Array<int>, b: Bag): int => "
                "a[1]; "
                "public static method operator *(a: Bag, b: Dictionary<string, "
                "int>): int => b[\"k\"]; "
                "public static method operator /(a: Bag, b: [2]int): int => "
                "b[1]; "
                "public static method operator mod(a: Bag, b: Set<int>): int => "
                "b.Count; end Bag; ",
                "var b := new Bag(1); Console.WriteLine(b + [3, 4]); "
                "Console.WriteLine([5, 6] - b); "
                "Console.WriteLine(b * [\"k\": 7]); "
                "Console.WriteLine(b / [8, 9]); "
                "Console.WriteLine(b mod [1, 1, 2]);"),
        "3\n6\n7\n9\n2\n");
}

// §5.1: a constant converts to a type whose range has it. The literal's
// elements are such constants, in both directions of the width.
BEZEL_TEST(collection_literal_operator_operand_11319,
           constant_elements_narrow_to_the_parameter_spec_5_1) {
    expectPrints(
        program("public record Bag(X: int) "
                "public static method operator +(a: Bag, b: Array<byte>): int "
                "=> b[1]; "
                "public static method operator -(a: Bag, b: Array<int>): int "
                "=> b[0] + b[1]; end Bag; ",
                "var b := new Bag(1); Console.WriteLine(b + [1, 200]); "
                "Console.WriteLine(b - [40L, 2L]);"),
        "200\n42\n");
}

// §22.6: "exact at the position when every element is exact at that type, and
// converting otherwise", in both declaration orders.
BEZEL_TEST(collection_literal_operator_operand_11319,
           exact_elements_select_the_overload_spec_22_6) {
    const std::string i =
        "public static method operator +(a: Bag, b: Array<int>): int => 1; ";
    const std::string d =
        "public static method operator +(a: Bag, b: Array<double>): int => 2; ";
    for (const std::string& pair : {i + d, d + i})
        expectPrints(program("public record Bag(X: int) " + pair + "end Bag; ",
                             "var b := new Bag(1); "
                             "Console.WriteLine(b + [5, 6]); "
                             "Console.WriteLine(b + [5.0, 6.0]);"),
                     "1\n2\n");
}

// §14.5: the parameter's type is the substituted one.
BEZEL_TEST(collection_literal_operator_operand_11319,
           generic_operator_substitutes_the_target_spec_14_5) {
    expectPrints(
        program("public record Box<T>(X: T) "
                "public static method operator +(a: Box<T>, b: Array<T>): T => "
                "b[1]; end Box; ",
                "Console.WriteLine(new Box<string>(\"a\") + [\"x\", \"y\"]); "
                "Console.WriteLine(new Box<byte>(1) + [2, 3]);"),
        "y\n3\n");
}

// §7.11: "=" on a nullable operand is null-safe: a present value reaches the
// operator, an absent one is unequal to every literal.
BEZEL_TEST(collection_literal_operator_operand_11319,
           nullable_operand_reaches_the_operator_spec_7_11) {
    expectPrints(
        program(bag("Array<int>") +
                    "public class S public static method Of(i: int): Bag? "
                    "if i = 0 then return null; end if; return new Bag(i); "
                    "end Of; end S; ",
                "for var i in 0..<3 do var b := S.Of(i); "
                "Console.WriteLine($\"{b = [5, 6]} {b <> [5, 6]}\"); end for;"),
        "False True\nFalse True\nTrue False\n");
}

// The caller owns the temporary, and an element read from a local keeps its own
// reference (§37.8). 200 iterations under the leak check.
BEZEL_TEST(collection_literal_operator_operand_11319,
           borrowed_string_elements_do_not_leak_spec_37_8) {
    expectChecked(
        program(bag("Array<string>"),
                "var b := new Bag(2); var n := 0; "
                "for var i in 0..<200 do var s := \"s\" + i.ToString(); "
                "if b = [s, s] then n := n + 1; end if; "
                "if b <> [s, \"t\" + s] then n := 0; end if; end for; "
                "Console.WriteLine(n);"),
        "200\n");
}

BEZEL_TEST(collection_literal_operator_operand_11319,
           owning_and_dictionary_temporaries_do_not_leak_spec_37_8) {
    expectChecked(
        program("public class Item public N: int; public constructor(n: int) "
                "N := n; end constructor; end Item; "
                "public record Bag(X: int) "
                "public static method operator +(a: Bag, b: OwningArray<Item>): "
                "int => b[1].N; "
                "public static method operator -(a: Bag, b: Dictionary<string, "
                "string>): int => b.Count; end Bag; ",
                "var b := new Bag(1); var n := 0; "
                "for var i in 0..<200 do var s := \"s\" + i.ToString(); "
                "n := n + (b + [new Item(i), new Item(1)]); "
                "n := n + (b - [\"k\": s, s: \"v\"]); end for; "
                "Console.WriteLine(n);"),
        "600\n");
}

// Every operator reads its operands (§25), so the slots of an inline array
// literal give their references back as they do at "=" and at a call (§37.8).
BEZEL_TEST(collection_literal_operator_operand_11319,
           inline_array_string_elements_do_not_leak_spec_37_8) {
    expectChecked(
        program("public record Bag(X: int) "
                "public static method operator +(a: Bag, b: [2]string): int => "
                "b[1].Length; "
                "public static method operator -(a: [2]string, b: Bag): int => "
                "a[0].Length; end Bag; ",
                "var b := new Bag(1); var n := 0; "
                "for var i in 100..<300 do var s := \"s\" + i.ToString(); "
                "n := n + (b + [s, s + \"t\"]) + ([s, s + \"t\"] - b); end for; "
                "Console.WriteLine(n);"),
        "1800\n");
}

// The operator's return ends the frame's use of the temporary on the unwind
// path too.
BEZEL_TEST(collection_literal_operator_operand_11319,
           throwing_operator_releases_the_temporary_spec_37_8) {
    expectChecked(
        program("public record Bag(X: int) "
                "public static method operator +(a: Bag, b: Array<string>): int "
                "throw new InvalidOperationException(b[0]); end operator +; "
                "end Bag; ",
                "var b := new Bag(1); var n := 0; "
                "for var i in 0..<200 do var s := \"s\" + i.ToString(); "
                "try n := n + (b + [s, \"t\" + s]); "
                "catch InvalidOperationException => n := n + 1; end; end for; "
                "Console.WriteLine(n);"),
        "200\n");
}
