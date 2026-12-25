// Regression rows for #11459 (§17.14 / §5.1 / §6.2, v0.377): a constant's
// value is the value of its INITIALIZER, at the constant's DECLARED type —
// and every reading of it answers that ONE value.
//
// §17.14 (v0.377), QUOTED: "A constant expression is evaluated at compile
// time under the same semantics the expression has at run time — §6.1
// checked integer arithmetic …". §6.2 (v0.377), QUOTED: "When operands
// have different types, the smaller-range operand is implicitly promoted to
// the larger type using §5.1's implicit conversions. The result has the
// larger type."
//
// THE BUG. The compiler materialized a constant's value at the width of its
// INITIALIZER, and only for a value that folded to an LLVM CONSTANT. A
// checked `+` lowers to `sadd_with_overflow`, whose result is not a
// constant — so `const X: int := -7; const R: long := X + 2;` left an `i32`
// where an `i64` was expected, and the consumers disagreed: the
// interpolation and the `Console.WriteLine` argument read the ZERO-EXTENDED
// 32-bit pattern (4294967291), while the `long` local's initializer and the
// constant's arithmetic read the correct -5. ONE constant, TWO values.
//
// The second half of the same defect: the conversion that DID run read its
// source as SIGNED always, so `const X: uint := 4294967295u; const R: long
// := X;` answered -1.
//
// The rows below pin one value per reading, and the widening targets
// (§5.1's implicit conversions) that the const's declared type names. The
// controls pin the neighbours: the run-time twin and a literal constant.
//
// Cite: language spec §17.14 / §5.1 / §6.2 (v0.377).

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

// The program is ACCEPTED and prints every expected value.
//
// The needles are SUBSTRINGS of the program's output: the repro prints
// four labelled lines, so the row asks for each label's value. A single
// wrong value cannot satisfy a labelled needle ("interp=-5" is not in
// "interp=4294967291").
bool printsAll(const std::string& program,
               const std::vector<std::string>& expected) {
    auto r = runAot(program);
    if (!r.ran) return false;
    if (r.exitCode != 0) return false;
    for (const std::string& e : expected)
        if (r.stdoutText.find(e) == std::string::npos) return false;
    return true;
}

// The program is ACCEPTED and prints the expected value — EXACTLY. A
// substring test would be vacuous for a decimal: the base's wrong answer
// (the `i32`'s bits read as a decimal, "1360041547066457821544455")
// CONTAINS the right answer's digits, so only an exact comparison tells
// the value from the wrong one.
bool printsExactly(const std::string& program, const std::string& expected) {
    auto r = runAot(program);
    if (!r.ran) return false;
    if (r.exitCode != 0) return false;
    std::string out = r.stdoutText;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();
    return out == expected;
}

}  // namespace

// ===========================================================================
// RED — every reading of one constant answers the same value.
// ===========================================================================

// §17.14 / §6.2: the constant holds -5, and the interpolation, the `long`
// local, the copy in another constant and the arithmetic all answer -5.
// RED on the base: the interpolation and the copy printed 4294967291 (the
// zero-extended 32-bit pattern).
BEZEL_TEST(const_value_declared_type_11459,
           long_const_from_int_expr_answers_one_value_spec_17_14) {
    BEZEL_EXPECT_TRUE(printsAll(R"(
module M;
import System;
public class K
  public const X: int := -7;
  public const R: long := X + 2;
  public const Q: long := K.R;
end K;
public class Program
  public static method Main(): int
    var v: long := K.R;
    Console.WriteLine($"interp={K.R}");
    Console.WriteLine($"local={v}");
    Console.WriteLine($"q={K.Q}");
    Console.WriteLine($"plus={K.R + 1L}");
    return 0;
  end Main;
end Program;
)",
                                {"interp=-5", "local=-5", "q=-5", "plus=-4"}));
}

// §5.1: the source's SIGNEDNESS decides the widening — a `uint` source
// zero-extends, so the constant holds 4294967295, not -1.
// RED on the base: the constant answered -1.
BEZEL_TEST(const_value_declared_type_11459,
           uint_const_read_as_long_keeps_its_value_spec_5_1) {
    BEZEL_EXPECT_TRUE(printsExactly(R"(
module M;
import System;
public class K
  public const X: uint := 4294967295u;
  public const R: long := X;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                "4294967295"));
}

// §5.1: an integer widens to `double` — the constant holds 7.0.
// RED on the base: the program was REFUSED ("Call parameter type does not
// match function signature!") — the `i32` reached the `double` consumer.
BEZEL_TEST(const_value_declared_type_11459,
           double_const_from_int_expr_holds_the_value_spec_5_1) {
    BEZEL_EXPECT_TRUE(printsExactly(R"(
module M;
import System;
public class K
  public const X: int := 7;
  public const R: double := X + 0;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                "7"));
}

// §5.1: an integer widens to `decimal` — the constant holds 7, as the
// decimal's own text reads it.
// RED on the base: the constant held garbage (the `i32`'s bits read as a
// decimal).
BEZEL_TEST(const_value_declared_type_11459,
           decimal_const_from_int_expr_holds_the_value_spec_5_1) {
    BEZEL_EXPECT_TRUE(printsExactly(R"(
module M;
import System;
public class K
  public const X: int := 7;
  public const R: decimal := X + 0;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                "7"));
}

// ===========================================================================
// CONTROLS — the neighbours that must keep their verdicts.
// ===========================================================================

// CONTROL: the run-time twin of the first row — the value the constant must
// hold, computed at run time.
BEZEL_TEST(const_value_declared_type_11459,
           runtime_twin_holds_the_same_value_spec_17_14) {
    BEZEL_EXPECT_TRUE(printsAll(R"(
module M;
import System;
public class Program
  public static method Main(): int
    var x: int := -7;
    var r: long := x + 2;
    Console.WriteLine($"local={r}");
    return 0;
  end Main;
end Program;
)",
                                {"local=-5"}));
}

// CONTROL: a literal constant — the shape that was always right.
BEZEL_TEST(const_value_declared_type_11459,
           literal_const_holds_its_value_spec_17_14) {
    BEZEL_EXPECT_TRUE(printsAll(R"(
module M;
import System;
public class K
  public const R: long := -7;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                {"-7"}));
}
