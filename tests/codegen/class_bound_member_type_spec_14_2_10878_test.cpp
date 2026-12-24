// Regression tests for #10878: a field or an indexer of a constructed generic
// class, read on a receiver whose type is a type parameter bounded by that
// class (`b: U where U: Bv<int>`), was typed as the class's own bare `T`. A
// property had the bound's type already (#10602).
//
// §14.2 (v0.366): inside the generic body the surface of `U` is that of its
// bound. §14.1: the bound `Bv<int>` is an instantiation, so its member of type
// `T` is an `int` there.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

const char* const kBv =
    "public class Bv<T>\n"
    "  public V: T;\n"
    "  public property P: T => this.V;\n"
    "  public property [i: int]: T => this.V;\n"
    "  public constructor(v: T) this.V := v; end constructor;\n"
    "end Bv;\n";

// `G.Use<U>(b: U): result where U: Bv<argument>` returning `expr`.
std::string useMethod(const std::string& argument, const std::string& result,
                      const std::string& expr) {
    return "public class G\n"
           "  public static method Tk(ref x: int): int => x;\n"
           "  public static method Use<U>(b: U): " + result +
           " where U: Bv<" + argument + "> => " + expr + ";\n"
           "end G;\n";
}

std::string mainPrinting(const std::string& argument, const std::string& value) {
    return "public class Program\n"
           "  public static method Main(): int\n"
           "    using var b := new Bv<" + argument + ">(" + value + ");\n"
           "    Console.WriteLine(G.Use(b));\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectOutput(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out + "\n");
}

void expectPrints(const std::string& expr, const std::string& out) {
    expectOutput(runAot("module P;\n" + std::string(kBv) +
                        useMethod("int", "int", expr) +
                        mainPrinting("int", "5")),
                 out);
}

}  // namespace

BEZEL_TEST(class_bound_member_type_spec_14_2_10878, field_is_a_ref_argument) {
    expectPrints("G.Tk(ref b.V)", "5");
}

BEZEL_TEST(class_bound_member_type_spec_14_2_10878, field_is_an_operand) {
    expectPrints("b.V + 1", "6");
}

BEZEL_TEST(class_bound_member_type_spec_14_2_10878, indexer_is_an_operand) {
    expectPrints("b[0] + 1", "6");
}
