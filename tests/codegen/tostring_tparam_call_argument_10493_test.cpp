// Fix #10493 -- `ToString(format)` (and the `?.` spellings) over an
// `IFormattable`-bound type parameter, written as a CALL ARGUMENT, hard-failed
// with "internal: lowerExpr returned null for call argument in
// buildOrderedArgs -- #1386" (spec §14.1 / §14.2 rule 6 / §7.5 rule 2,
// stdlib §2.18, v0.361).
//
// THE DEFECT. Every generic declaration is also emitted ONCE as an erased
// TEMPLATE whose type parameters are the `int` (i32) placeholder (§14.1; the
// #6933 / #5035 comments in LlvmBackend_Calls2.cpp / LlvmBackend_Exprs.cpp). The
// template read `e.ToString("D3")` over `T` through the placeholder-`int`
// resolution (`genericParamSoundAtI32ForPlaceholder`) only for a bound that is
// a SYNTHESIZED builtin interface declaration; `IFormattable` is a builtin
// interface HEAD with no declaration, so the call had no lowering: `lowerExpr`
// returned null, which a `return` degrades to a zero value but a CALL ARGUMENT
// turns into the internal ERROR #1386 -- a legal program refused. The `?.`
// spelling over `T?` then had the same hole one layer down (its `.` twin was
// handed the `{ i8, i32 }` carrier where its static type said `int`).
//
// ORACLE. `runAotChecked`: the program must compile, run, print the exact
// text, and (generated-code ASan + LSan, 200 iterations) leak nothing.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string prog(const std::string& methods, const std::string& calls) {
    return
        "module M;\n"
        "public class Program\n"
        "  static method Id(s: string): string\n"
        "    return s;\n"
        "  end Id;\n" + methods +
        "  public static method Main(): int\n"
        "    var nothing: int? := null;\n"
        "    var a: string := \"\";\n"
        "    var b: string := \"\";\n"
        "    var c: string := \"\";\n"
        "    for var i in 0..<200 do\n" + calls +
        "    end for;\n"
        "    Console.WriteLine(a);\n"
        "    Console.WriteLine(b);\n"
        "    Console.WriteLine(c);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// The `.` spelling, with a format and without, at int and double (stdlib
// §2.18: `D3` zero-pads an integer to three digits, `F2` is fixed-point with
// two decimals).
BEZEL_TEST(tostring_tparam_call_argument_10493,
           dot_spelling_as_a_call_argument_lowers_and_renders) {
    const JitResult r = runAotChecked(prog(
        "  static method DF<T>(e: T): string where T: IFormattable\n"
        "    return Id(e.ToString(\"D3\"));\n"
        "  end DF;\n"
        "  static method FF<T>(e: T): string where T: IFormattable\n"
        "    return Id(e.ToString(\"F2\"));\n"
        "  end FF;\n"
        "  static method D0<T>(e: T): string where T: IFormattable\n"
        "    return Id(e.ToString());\n"
        "  end D0;\n",
        "      a := DF<int>(7);\n"
        "      b := FF<double>(1.5);\n"
        "      c := D0<int>(7);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "007\n1.50\n7\n");
}

// The `?.` spelling (§7.5 rule 2: `x?.M` resolves `M` as `x.M` does), present
// and null, with a format and without.
BEZEL_TEST(tostring_tparam_call_argument_10493,
           nullcond_spelling_as_a_call_argument_lowers_and_renders) {
    const JitResult r = runAotChecked(prog(
        "  static method NF<T>(e: T?): string where T: IFormattable\n"
        "    return Id(e?.ToString(\"D3\") ?? \"n\");\n"
        "  end NF;\n"
        "  static method N0<T>(e: T?): string where T: IFormattable\n"
        "    return Id(e?.ToString() ?? \"n\");\n"
        "  end N0;\n",
        "      a := NF<int>(7);\n"
        "      b := N0<int>(7);\n"
        "      c := NF<int>(nothing) + N0<int>(nothing);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "007\n7\nnn\n");
}
