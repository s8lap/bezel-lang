// Regression rows for #11464 (§6.5 / §17.14, v0.377): a constant shift is
// cut to the width and sign of its LEFT operand's TYPE — the named-`const`
// spelling and the literal spelling are ONE expression.
//
// §6.5 (v0.377), QUOTED: "A shift's result type is the type of its left
// operand. … The shift count's domain is `0` through `width−1`, where
// width is the bit width of the left (shifted) operand's type — `0..31` for
// the 32-bit types (`int`/`uint`) … Within the domain, bits shifted beyond
// the left operand's width are discarded silently — that is the operation,
// exactly as `&` discards bits — and the result never faults."
//
// THE BUG. The compiler's shared constant folder (`src/sema/ConstFold.cpp`)
// inferred the left operand's width from the AST SHAPE — a literal's suffix
// — and a named constant has no literal shape, so the width read as
// "unknown" and the fold kept its 64-bit value: `const X: int := 1; const
// R: int := X << 31;` folded to 2147483648, and the declaration's range
// check refused it as a non-fit — while the literal twin `1 << 31` folded
// to int.MinValue and was accepted. Two spellings of ONE expression
// disagreed, and the refused one is the one the rule requires.
//
// The rows below pin the named-`const` spelling at three widths. The
// controls pin the two neighbours: the literal twin (accepted, and it must
// stay so) and the out-of-domain count (refused, and it must stay so).
//
// Cite: language spec §6.5 / §17.14 (v0.377).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

// The program is ACCEPTED and prints the expected value — EXACTLY. A
// substring test would let a wrong value satisfy the row (the digits of
// one wrong answer are another's), so the comparison is exact.
bool printsValue(const std::string& program, const std::string& expected) {
    auto r = runAot(program);
    if (!r.ran) return false;
    if (r.exitCode != 0) return false;
    std::string out = r.stdoutText;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();
    return out == expected;
}

// The program is REFUSED, and the diagnostic carrying the expected TEXT sits
// at a REAL LOCATION.
bool refusedWith(const std::string& program,
                 const std::vector<std::string>& needles) {
    auto r = runAot(program);
    if (!r.diagnostics.hasErrors()) return false;
    for (const std::string& needle : needles)
        if (!diagnosticMessageContains(r, needle.c_str())) return false;
    return bezel::test::failedAtCompileTimeWithRealLocation(r);
}

}  // namespace

// ===========================================================================
// RED — the named-`const` left operand is cut to its own type's width.
// ===========================================================================

// §6.5: `int.MinValue` is the `int` shift of 1 by 31 — the count is in the
// domain `0..31`, the bits above the 32nd are discarded, and the result is
// int.MinValue, which is representable: the constant is ACCEPTED and holds
// -2147483648.
// RED on the base: refused — "const `R` initializer value 2147483648 does
// not fit its declared type".
BEZEL_TEST(const_shift_left_width_11464,
           named_const_int_shift_31_holds_int_min_spec_6_5) {
    BEZEL_EXPECT_TRUE(printsValue(R"(
module M;
import System;
public class K
  public const X: int := 1;
  public const R: int := X << 31;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                  "-2147483648"));
}

// §6.5: the `sbyte` width — 1 shifted by 7 is sbyte.MinValue (-128), the
// bits above the 8th discarded.
// RED on the base: refused — "const `R` initializer value 128 does not fit
// its declared type".
BEZEL_TEST(const_shift_left_width_11464,
           named_const_sbyte_shift_7_holds_sbyte_min_spec_6_5) {
    BEZEL_EXPECT_TRUE(printsValue(R"(
module M;
import System;
public class K
  public const X: sbyte := 1;
  public const R: sbyte := X << 7;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                  "-128"));
}

// §6.5: the `uint` width — 4294967295 shifted left by 1 keeps the 32 bits
// the operation keeps: 4294967294 (the bits above the 32nd discarded, and
// the width is UNSIGNED, so the value does not become negative).
// RED on the base: refused — "const `R` initializer value 8589934590 does
// not fit its declared type".
BEZEL_TEST(const_shift_left_width_11464,
           named_const_uint_shift_1_is_truncated_spec_6_5) {
    BEZEL_EXPECT_TRUE(printsValue(R"(
module M;
import System;
public class K
  public const X: uint := 4294967295u;
  public const R: uint := X << 1;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                  "4294967294"));
}

// ===========================================================================
// CONTROLS — the two neighbours that must keep their verdicts.
// ===========================================================================

// CONTROL: the literal twin of the `int` row — the same expression written
// with a literal left operand. It was accepted on the base and must stay
// accepted, with the same value.
BEZEL_TEST(const_shift_left_width_11464,
           literal_twin_int_shift_31_holds_int_min_spec_6_5) {
    BEZEL_EXPECT_TRUE(printsValue(R"(
module M;
import System;
public class K
  public const R: int := 1 << 31;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                  "-2147483648"));
}

// CONTROL: the count OUTSIDE the domain is an evaluation fault (§6.5 /
// §17.14) and stays a compile error — the named-`const` spelling included.
BEZEL_TEST(const_shift_left_width_11464,
           named_const_out_of_domain_count_is_refused_spec_6_5) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class K
  public const X: int := 1;
  public const R: int := X << 32;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                  {"shift count 32 is outside the domain",
                                   "§6.5"}));
}
