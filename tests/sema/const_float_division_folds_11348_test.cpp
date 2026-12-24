// Regression test for #11348: a const initializer whose constant expression
// divides is REFUSED as a division by zero, even when the divisor is a
// floating-point or `decimal` zero — §6.3 gives a binary-float division NO
// division fault, and §6.4 gives a `decimal` division by zero a
// `DivideByZeroException` (not a compile-time refusal of the whole shape).
//
// Spec §17.14 (v0.376): "An evaluation FAULT — integer or `decimal` overflow,
// division or `mod` by zero, a shift count outside the §6.5 domain — is a
// compile error at the constant expression, never a deferred runtime fault."
// §6.3 (v0.376): "Division by zero produces `±Infinity` or `NaN`. No exception
// is raised" — a binary-float division, so `1.0 / 0.0` is a CONSTANT
// EXPRESSION whose value is `Infinity`, and `0.0 / 0.0` is `NaN`.
// §6.4 (v0.376): a `decimal` division by zero raises `DivideByZeroException`.
//
// The probe that refused these programs was
// `sema::containsConstDivByZero` — an AST-only, INTEGER-only walk: a
// `float`/`double`/`decimal` divisor does not fold as an integer, so the walk
// read "the divisor is not a non-zero integer" as "the divisor is zero" and
// reported a division by zero for a shape that has none.
//
// The rows below are RED on the base compiler (it refuses every one of them)
// and GREEN on the fix: each constant folds to the value the SAME expression
// has at run time, which the `*_matches_run_time` rows check directly.

#include <string>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The program's stdout, trimmed of the trailing newline. Empty when the
// program did not run (a compile reject).
std::string stdoutOf(const std::string& prog) {
    auto r = runAot(prog);
    if (!r.ran) return "<did-not-run>";
    std::string out = r.stdoutText;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();
    return out;
}

}  // namespace

// §6.3: `1.0 / 0.0` is `Infinity` — a constant expression, not a fault.
BEZEL_TEST(const_float_division_folds_11348,
           double_division_by_zero_folds_to_infinity) {
    BEZEL_EXPECT_EQ(
        stdoutOf("module M; "
                 "import System; "
                 "public class K "
                 "  public const A: double := 1.0 / 0.0; "
                 "  public static method Main(): int "
                 "    Console.WriteLine($\"{K.A}\"); "
                 "    return 0; "
                 "  end Main; "
                 "end K;"),
        "Infinity");
}

// §6.3: `0.0 / 0.0` is `NaN`.
BEZEL_TEST(const_float_division_folds_11348,
           double_zero_over_zero_folds_to_nan) {
    BEZEL_EXPECT_EQ(
        stdoutOf("module M; "
                 "import System; "
                 "public class K "
                 "  public const A: double := 0.0 / 0.0; "
                 "  public static method Main(): int "
                 "    Console.WriteLine($\"{K.A}\"); "
                 "    return 0; "
                 "  end Main; "
                 "end K;"),
        "NaN");
}

// §6.3 / §4.3: the folded `double` division is the run-time one.
BEZEL_TEST(const_float_division_folds_11348,
           double_division_matches_run_time) {
    BEZEL_EXPECT_EQ(
        stdoutOf("module M; "
                 "import System; "
                 "public class K "
                 "  public const A: double := 1.0 / 3.0; "
                 "  public static method Main(): int "
                 "    var r: double := 1.0 / 3.0; "
                 "    Console.WriteLine($\"{K.A} {r} {K.A = r}\"); "
                 "    return 0; "
                 "  end Main; "
                 "end K;"),
        "0.3333333333333333 0.3333333333333333 True");
}

// §4.3: a `float` constant folds at the FLOAT width, not at the `double`
// one — `1.0f / 3.0f` is the single-precision value.
BEZEL_TEST(const_float_division_folds_11348,
           float_division_folds_at_float_width) {
    BEZEL_EXPECT_EQ(
        stdoutOf("module M; "
                 "import System; "
                 "public class K "
                 "  public const A: float := 1.0f / 3.0f; "
                 "  public static method Main(): int "
                 "    var r: float := 1.0f / 3.0f; "
                 "    Console.WriteLine($\"{K.A} {r} {K.A = r}\"); "
                 "    return 0; "
                 "  end Main; "
                 "end K;"),
        "0.33333334 0.33333334 True");
}

// §6.4: a `decimal` division folds like the run-time one.
BEZEL_TEST(const_float_division_folds_11348,
           decimal_division_matches_run_time) {
    BEZEL_EXPECT_EQ(
        stdoutOf("module M; "
                 "import System; "
                 "public class K "
                 "  public const A: decimal := 1m / 3m; "
                 "  public static method Main(): int "
                 "    var r: decimal := 1m / 3m; "
                 "    Console.WriteLine($\"{K.A} {r} {K.A = r}\"); "
                 "    return 0; "
                 "  end Main; "
                 "end K;"),
        "0.3333333333333333333333333333 0.3333333333333333333333333333 True");
}

// §6.4: a `decimal` `mod` folds like the run-time one.
BEZEL_TEST(const_float_division_folds_11348,
           decimal_modulo_matches_run_time) {
    BEZEL_EXPECT_EQ(
        stdoutOf("module M; "
                 "import System; "
                 "public class K "
                 "  public const A: decimal := 7m mod 2m; "
                 "  public static method Main(): int "
                 "    var r: decimal := 7m mod 2m; "
                 "    Console.WriteLine($\"{K.A} {r} {K.A = r}\"); "
                 "    return 0; "
                 "  end Main; "
                 "end K;"),
        "1 1 True");
}

// CONTROL (one of the suite's two): §17.14 — an INTEGER division by zero is
// still an evaluation fault, and a compile error at the constant expression.
// Red under a wrong fix that drops the integer arm of the div-by-zero probe.
BEZEL_TEST(const_float_division_folds_11348,
           integer_division_by_zero_is_still_refused) {
    auto r = runAot("module M; "
                    "import System; "
                    "public class K "
                    "  public const A: int := 5 / 0; "
                    "  public static method Main(): int "
                    "    return 0; "
                    "  end Main; "
                    "end K;");
    BEZEL_EXPECT_FALSE(r.ran);
    bool saw = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("division or modulo by zero") != std::string::npos)
            saw = true;
    BEZEL_EXPECT_TRUE(saw);
}
