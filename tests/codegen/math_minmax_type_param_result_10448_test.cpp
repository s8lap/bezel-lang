// fix #10448 -- `Math.Min<T>` / `Max<T>` / `Clamp<T>` called inside a generic
// body whose `T` is a TYPE PARAMETER IN SCOPE (`where T: IComparable<T>`):
// the call's type is T, so a member call on its result resolves against T's
// bound.
//
// SPEC. stdlib §2.2 (v0.361) declares
//     Min<T>(a: T, b: T): T      (likewise `Max`, and
//     Clamp<T>(value: T, low: T, high: T): T)
// each bounded by the self-comparable interface (stdlib §2.8): the result is
// a T. spec §14.2 (*A type parameter as the type argument*, case 1): `P`
// satisfies the constraint through its own `where` clause, and a member call
// on a T-typed value is resolved against T's bounds, so
// `Math.Min<T>(a, b).CompareTo(a)` is the bound's `CompareTo`.
//
// THE DEFECT (MEASURED on the base, r30-c1). Sema typed the call at the
// registry's `int` placeholder when T was a type parameter (the typing arm
// needs a declared Named operand, and a type parameter has none). The member
// call on the result was resolved against `int`, did not lower, and the
// method degraded to `return 0` behind a "#2491" warning: a silent wrong
// value (`Gen<Animal>(d, e)` printed 0, not -2).
//
// ORACLE. `runAot` (the strict AOT oracle). Each row asserts the PRINTED
// value; a degraded return prints 0, which no row expects. (`runAot` fills
// diagnostics only on a reject, so the absence of the #2491 warning is
// asserted through the value, not the diagnostics.)

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {
// One program over the four T kinds. `body` is the generic body's return
// expression over `a`, `b` (and `c` for Clamp); `call` selects the member.
std::string prog(const std::string& expr, const std::string& extraBound = "") {
    return "module P;\n"
           "public interface IKeyed\n"
           "  method Key(): int;\n"
           "end IKeyed;\n"
           "public class Animal: IComparable<Animal>, IKeyed\n"
           "  public K: int;\n"
           "  public constructor(k: int) this.K := k; end constructor;\n"
           "  public method CompareTo(other: Animal): int => this.K - other.K;\n"
           "  public method Key(): int => this.K;\n"
           "end Animal;\n"
           "public record Pt(X: int): IComparable<Pt>, IKeyed\n"
           "  public method CompareTo(other: Pt): int => this.X - other.X;\n"
           "  public method Key(): int => this.X;\n"
           "end Pt;\n"
           "public class Program\n"
           "  public static method Gen<T>(a: T, b: T, c: T): int\n"
           "      where T: IComparable<T>" + extraBound + "\n"
           "    return " + expr + ";\n"
           "  end Gen;\n"
           "  public static method Main(): int\n"
           "    using var d := new Animal(3);\n"
           "    using var e := new Animal(1);\n"
           "    using var f := new Animal(2);\n"
           "    var p := new Pt(3);\n"
           "    var q := new Pt(1);\n"
           "    var r := new Pt(2);\n"
           "    Console.WriteLine(Gen<Animal>(d, e, f).ToString());\n"
           "    Console.WriteLine(Gen<int>(4, 2, 3).ToString());\n"
           "    Console.WriteLine(Gen<string>(\"b\", \"a\", \"c\").ToString());\n"
           "    Console.WriteLine(Gen<Pt>(p, q, r).ToString());\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectRows(const std::string& src, const std::string& want) {
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, want);
}
}  // namespace

// Min(a, b) is the lesser operand; CompareTo(a) is its order against a.
//   Animal: Min(3,1)=1 -> 1-3 = -2.  int: Min(4,2)=2 -> -1 (sign).
//   string: Min("b","a")="a" -> negative. Pt: Min(3,1)=1 -> 1-3 = -2.
BEZEL_TEST(math_minmax_type_param_result_10448,
           min_explicit_member_call_compareto_stdlib_2_2) {
    expectRows(prog("Math.Min<T>(a, b).CompareTo(a)"), "-2\n-1\n-1\n-2\n");
}

BEZEL_TEST(math_minmax_type_param_result_10448,
           min_inferred_member_call_compareto_stdlib_2_2) {
    expectRows(prog("Math.Min(a, b).CompareTo(a)"), "-2\n-1\n-1\n-2\n");
}

// Max(a, b) is the greater operand: Max(3,1)=3 -> compare with b(1): 2.
BEZEL_TEST(math_minmax_type_param_result_10448,
           max_member_call_compareto_stdlib_2_2) {
    expectRows(prog("Math.Max<T>(a, b).CompareTo(b)"), "2\n1\n1\n2\n");
    expectRows(prog("Math.Max(a, b).CompareTo(b)"), "2\n1\n1\n2\n");
}

// Clamp(value, low, high) compared with a: Animal Clamp(3,1,2)=2 -> -1; int
// Clamp(4,2,3)=3 -> -1; string Clamp("b","a","c")="b" -> 0; Pt -> -1.
BEZEL_TEST(math_minmax_type_param_result_10448,
           clamp_member_call_compareto_stdlib_2_2) {
    expectRows(prog("Math.Clamp<T>(a, b, c).CompareTo(a)"),
               "-1\n-1\n0\n-1\n");
}

// A member of a SECOND bound (`IKeyed`) is reachable on the result: it is a T.
// Int and string do not implement IKeyed, so this row is over the user types.
BEZEL_TEST(math_minmax_type_param_result_10448,
           min_member_call_user_bound_method_spec_14_2) {
    std::string src = prog("Math.Min<T>(a, b).Key()", ", IKeyed");
    // Narrow Main to the two IKeyed instantiations.
    auto cut = [&](const std::string& line) {
        auto at = src.find(line);
        if (at != std::string::npos) src.erase(at, line.size());
    };
    cut("    Console.WriteLine(Gen<int>(4, 2, 3).ToString());\n");
    cut("    Console.WriteLine(Gen<string>(\"b\", \"a\", \"c\").ToString());\n");
    expectRows(src, "1\n1\n");
}

// A `.ToString()` on the result: the string of the selected operand.
BEZEL_TEST(math_minmax_type_param_result_10448,
           min_member_call_tostring_stdlib_2_2) {
    auto r = runAot(std::string(
        "module P;\n"
        "public class Program\n"
        "  public static method Gen<T>(a: T, b: T): string\n"
        "      where T: IComparable<T>\n"
        "    return Math.Min<T>(a, b).ToString();\n"
        "  end Gen;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Gen<int>(4, 2));\n"
        "    Console.WriteLine(Gen<string>(\"b\", \"a\"));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2\na\n"));
}
