// Regression rows for #11461 (§6.1 / §17.14, v0.377): a constant
// expression that FAULTS is a compile error AT the constant expression —
// never a deferred run-time fault, and never a compiler crash.
//
// §6.1 (v0.377), QUOTED: "a constant expression is evaluated at compile time
// under the same semantics the expression has at run time — §6.1 checked
// integer arithmetic …". §17.14 (v0.377), QUOTED: "An evaluation fault —
// integer or `decimal` overflow, division or `mod` by zero, a shift count
// outside the §6.5 domain — is a compile error at the constant expression,
// never a deferred runtime fault".
//
// THE BUG. The compiler's shared constant folder (`src/sema/ConstFold.cpp`,
// `foldIntConst`) computed the integer division in the HOST's signed
// `long long`. `long.MinValue / -1` is 2^63 — not representable — so the
// host's division is undefined behaviour, and on x86-64 it is an `idiv`
// that TRAPS: the compiler died with SIGFPE (measured: exit status 136)
// and printed NO diagnostic at all. The same trap fired for `mod`, whose
// mathematical result on that pair is 0.
//
// The rows below pin the two halves of the rule: the `/` repro is REFUSED
// with §6.1's overflow diagnostic (the fault is a compile error, at the
// constant expression), and the `mod` twin is ACCEPTED and holds 0 (the
// remainder is representable, so it is not a fault at all — the same
// answer the run-time `mod` gives).
//
// Cite: language spec §6.1 / §17.14 / §4.2 (v0.377).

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

// `long.MinValue`, spelled the way §4.2 allows: the magnitude 2^63 does not
// fit in `long`, so it is written as the difference that has the value.
const char* kMinLong = "0 - 9223372036854775807L - 1";

// The program is ACCEPTED and prints the expected value — EXACTLY. A
// substring test would be vacuous here: every wrong value of that
// expression contains a `0` (the digits of `long.MinValue`), so only an
// exact comparison tells the value from the wrong one.
bool printsExactly(const std::string& program, const std::string& expected) {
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
//
// EVERY needle must be present: a needle that merely repeats a word the
// diagnostic happens to contain would let a diagnostic about a DIFFERENT
// fault satisfy the row. `failedAtCompileTimeWithRealLocation` is what
// separates the base's CRASH (whose "diagnostic" is the driver's stderr,
// with no location) from a real refusal.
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
// RED — the division whose quotient is not representable is a compile error.
// ===========================================================================

// §6.1 / §17.14: `long.MinValue / -1` overflows, so the constant expression
// FAULTS, and the fault is a compile error at the constant expression.
// RED on the base: the compiler SIGFPE'd (no diagnostic at all).
BEZEL_TEST(const_fault_overflow_11461,
           long_min_div_neg_one_is_refused_spec_6_1) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class K
  public const X: long := 0 - 9223372036854775807L - 1;
  public const R: long := X / -1;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                  {"constant evaluation overflows",
                                   "`-9223372036854775808 / -1`",
                                   "§6.1"}));
}

// §6.1 / §17.14: the LOCAL const twin faults the same way — the rule is the
// rule's, not the declaration form's.
// RED on the base: the compiler SIGFPE'd.
BEZEL_TEST(const_fault_overflow_11461,
           local_long_min_div_neg_one_is_refused_spec_17_14) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    const X: long := 0 - 9223372036854775807L - 1;
    const R: long := X / -1;
    Console.WriteLine($"{R}");
    return 0;
  end Main;
end Program;
)",
                                  {"constant evaluation overflows",
                                   "`-9223372036854775808 / -1`"}));
}

// ===========================================================================
// RED — the remainder is representable, so it is NOT a fault: 0.
// ===========================================================================

// §6.1: `long.MinValue mod -1` is 0 — the mathematical remainder is
// representable, so the expression does not fault, and the constant holds 0.
// The run-time twin prints 0 as well.
// RED on the base: the compiler SIGFPE'd (the host's `%` traps on that
// pair).
BEZEL_TEST(const_fault_overflow_11461,
           long_min_mod_neg_one_is_zero_spec_6_1) {
    BEZEL_EXPECT_TRUE(printsExactly(R"(
module M;
import System;
public class K
  public const X: long := 0 - 9223372036854775807L - 1;
  public const R: long := X mod -1;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                "0"));
}

// ===========================================================================
// CONTROLS — the neighbouring shapes that must keep their verdicts.
// ===========================================================================

// CONTROL: the negation of `long.MinValue` has no representable result, and
// §6.1 refuses it as a compile error — the diagnostic the base already
// produced, unchanged by this fix.
BEZEL_TEST(const_fault_overflow_11461,
           negation_of_long_min_is_refused_spec_6_1) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class K
  public const X: long := 0 - 9223372036854775807L - 1;
  public const R: long := -X;
end K;
public class Program
  public static method Main(): int
    Console.WriteLine($"{K.R}");
    return 0;
  end Main;
end Program;
)",
                                  {"unary `-` on the constant expression of "
                                   "value -9223372036854775808"}));
}

// CONTROL: the run-time twin of the refused division — §6.1's checked
// arithmetic raises OverflowException at run time (the exit status 70), the
// behaviour the constant fold mirrors.
BEZEL_TEST(const_fault_overflow_11461,
           runtime_div_by_neg_one_overflows_spec_6_1) {
    auto r = runAot(R"(
module M;
import System;
public class Program
  public static method Main(): int
    var x: long := 0 - 9223372036854775807L - 1;
    var q: long := x / -1;
    Console.WriteLine($"{q}");
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 70);
}
