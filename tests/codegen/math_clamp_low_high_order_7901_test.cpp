// Issue #7901 (stdlib §2.2 *Math*, v0.350) -- `Math.Clamp` returns `low`
// when `value` compares less than `low`, `high` when it compares greater
// than `high`, and `value` otherwise.
//
// THE GOVERNING TEXT. stdlib §2.2 (v0.361), "What `Min`, `Max`, and `Clamp`
// compute":
//
//   "`Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
//   `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise ...
//   `Clamp(value, low, high)` returns `low` when `value` compares less than
//   `low`, `high` when it compares greater than `high`, and `value`
//   otherwise."
//
// WHAT THIS FILE PINS NOW (a behaviour flip, fix #10108). The paragraph above
// is only the WHOLE rule in v0.361 — the same section adds, in the
// sentence right after it:
//
//   "Those three results answer the call only where `low` does not compare
//   greater than `high`: where it does (`low.CompareTo(high) > 0`), the call
//   raises `ArgumentException` whatever `value` is, as the declaration's
//   annotation states."
//
// and in the section's "Raises." paragraph:
//
//   "**Raises.** `Clamp` raises `ArgumentException` when `low` compares
//   greater than `high` ... Non-throwing form: none for either -- a
//   precondition."
//
// So `low > high` is not a fourth RESULT, it is a PRECONDITION: the call
// RAISES `ArgumentException`. The rows below therefore pin the RAISE, one
// row per arm of the same call, and the row that pins the order itself
// (the legal range) is unchanged.
//
// WHAT WAS FLIPPED, AND WHY. This file was written under v0.350, which said
// only the three results, and it pinned `low > high` returning `low` for
// the integer, the floating, the `long` and the `TimeSpan` arms. v0.355
// added the raise sentence to the same paragraph and v0.361 added the
// "Raises." paragraph; the rows that pinned the old reading contradicted
// the documents, so they now pin the documents' content. The ROWS' NAMES
// changed with their expectation (a name that says "returns low" would be a
// lie), and the commit body names each flipped test.
//
// ORACLE. `runAot` (the AOT path). Every row asserts the EXACT STDOUT and
// the EXACT EXIT CODE -- a VALUE oracle, never "no diagnostic was produced"
// -- so the raise is pinned by what the program does.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace {

using bezel::test::JitResult;
using bezel::test::runAot;

std::string prog(const std::string& body) {
    return "module M;\n"
           "import System;\n"
           "public class C\n"
           "  public static method Main(): int\n" + body +
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

// A call whose `low` compares greater than `high` RAISES: with no handler
// the runtime reports the fault and exits 70 (EX_SOFTWARE, §33.3 / §31.4),
// and the program prints nothing on stdout.
void expectRaise(const std::string& body) {
    JitResult r = runAot(prog(body));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 70);
    std::string out = r.stdoutText;
    if (!out.empty() && out.back() == '\n') out.pop_back();
    BEZEL_EXPECT_EQ(out, "");
}

void expectStdout(const std::string& body, const std::string& expected) {
    JitResult r = runAot(prog(body));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string out = r.stdoutText;
    if (!out.empty() && out.back() == '\n') out.pop_back();
    BEZEL_EXPECT_EQ(out, expected);
}

}  // namespace

// =====================================================================
// ROW 1 -- the issue's own first repro: the INTEGER arm with
// `low > high`. stdlib §2.2: the call raises `ArgumentException`.
//
// Pre-fix (the v0.350 reading this file was written under): printed 10.
// Post-fix: raises, exits 70, prints nothing.
// =====================================================================
BEZEL_TEST(math_clamp_low_high_order_7901,
           the_integer_arm_raises_when_low_is_greater_than_high) {
    expectRaise("    Console.WriteLine(Math.Clamp(5, 10, 1));\n");
}

// =====================================================================
// ROW 2 -- the issue's own second repro: the FLOATING arm with
// `low > high`.
//
// Pre-fix: printed 10.
// Post-fix: raises, exits 70, prints nothing.
// =====================================================================
BEZEL_TEST(math_clamp_low_high_order_7901,
           the_floating_arm_raises_when_low_is_greater_than_high) {
    expectRaise("    Console.WriteLine(Math.Clamp(5.0, 10.0, 1.0));\n");
}

// =====================================================================
// ROW 3 -- the `long` arm (the same INTEGER arm at i64 width).
//
// Pre-fix: printed 10.
// Post-fix: raises, exits 70, prints nothing.
// =====================================================================
BEZEL_TEST(math_clamp_low_high_order_7901,
           the_long_arm_raises_when_low_is_greater_than_high) {
    expectRaise("    Console.WriteLine(Math.Clamp(5L, 10L, 1L));\n");
}

// =====================================================================
// ROW 4 -- a `TimeSpan` operand (one i64 tick count, stdlib §2.5) rides the
// same INTEGER arm, so the same raise applies to it.
//
// Pre-fix: printed 10.
// Post-fix: raises, exits 70, prints nothing.
// =====================================================================
BEZEL_TEST(math_clamp_low_high_order_7901,
           a_timespan_operand_raises_when_low_is_greater_than_high) {
    expectRaise("    Console.WriteLine(Math.Clamp(TimeSpan.FromTicks(1L), "
                "TimeSpan.FromTicks(10L), TimeSpan.FromTicks(5L)).Ticks);\n");
}

// =====================================================================
// CONTROL -- the NORMAL range (`low <= high`) is untouched: the value below
// the range, inside it, and above it. A VALUE oracle, green on both arms:
// the raise is a PRECONDITION, so it fires only where `low > high`.
//
// Pre-fix and post-fix: "10", "50", "100".
// =====================================================================
BEZEL_TEST(math_clamp_low_high_order_7901,
           the_normal_range_is_unchanged) {
    expectStdout("    Console.WriteLine(Math.Clamp(5, 10, 100));\n"
                 "    Console.WriteLine(Math.Clamp(50, 10, 100));\n"
                 "    Console.WriteLine(Math.Clamp(500, 10, 100));\n",
                 "10\n50\n100");
}

// =====================================================================
// ROW 6 -- the `decimal` arm of the same call: `low` (10m) compares
// greater than `high` (1m), so the call raises too.
//
// Pre-fix: printed 10.
// Post-fix: raises, exits 70, prints nothing.
// =====================================================================
BEZEL_TEST(math_clamp_low_high_order_7901,
           the_decimal_arm_raises_when_low_is_greater_than_high) {
    expectRaise("    Console.WriteLine(Math.Clamp(5m, 10m, 1m));\n");
}

// =====================================================================
// ROW 7 -- the `string` arm of the same call: `"z"` compares greater than
// `"a"`, so the call raises too.
//
// Pre-fix: printed z.
// Post-fix: raises, exits 70, prints nothing.
// =====================================================================
BEZEL_TEST(math_clamp_low_high_order_7901,
           the_string_arm_raises_when_low_is_greater_than_high) {
    expectRaise("    Console.WriteLine(Math.Clamp(\"m\", \"z\", \"a\"));\n");
}
