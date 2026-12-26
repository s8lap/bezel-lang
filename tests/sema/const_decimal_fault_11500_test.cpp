// Regression rows for #11500 (§6.4 / §17.14, v0.377): a LOCAL `const`
// initializer's DECIMAL fault is a compile error at the constant expression
// — never a deferred run-time fault.
//
// §17.14 (v0.377), QUOTED: "A constant expression is evaluated at compile
// time under the same semantics the expression has at run time — §6.1's
// checked integer arithmetic, §6.3's IEEE 754 …, §6.4's `decimal` … An
// evaluation fault — integer or `decimal` overflow, division or `mod` by
// zero, a shift count outside the §6.5 domain — is a compile error at the
// constant expression, never a deferred runtime fault". The same paragraph's
// *Type restriction on `const`*: "the three rejected examples under
// *Evaluation* are compile errors at local scope exactly as at class level,
// and a faulting constant expression is never reclassified as a runtime
// const".
//
// §6.4 (v0.377): "`decimal` arithmetic raises `OverflowException` on
// overflow and `DivideByZeroException` on division by zero".
//
// THE BUG. `const C: decimal := 1.0m / 0.0m;` compiled clean and raised
// `System.DivideByZeroException` at RUN time (measured: exit status 70) —
// the deferred runtime fault §17.14 forbids. The CLASS-level const with the
// identical initializer is refused ("the decimal constant expression `/`
// would raise `DivideByZeroException`"), and so is the same expression in a
// default value and as an explicit conversion's operand; the LOCAL const was
// the one position that missed.
//
// THE FIX. The local const's initializer is folded as a `decimal` constant
// expression (`foldNumConstExprTC`), the ONE fold that decides §6.4's
// faults; the fold reports the fault itself, at the faulting constant
// expression, with the text the class-level const already gets.
//
// Cite: language spec §6.4 / §17.14 / §6.3 (v0.377).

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

// The program is REFUSED, and the diagnostic carrying the expected TEXT sits
// at a REAL LOCATION.
//
// EVERY needle must be present: a needle that merely repeats a word the
// diagnostic happens to contain would let a diagnostic about a DIFFERENT
// fault satisfy the row. `failedAtCompileTimeWithRealLocation` is what
// separates a program's mere acceptance from a real refusal.
bool refusedWith(const std::string& program,
                 const std::vector<std::string>& needles) {
    auto r = runAot(program);
    if (r.diagnostics.hasErrors()) {
        for (const std::string& needle : needles)
            if (!diagnosticMessageContains(r, needle.c_str())) return false;
    }
    return bezel::test::failedAtCompileTimeWithRealLocation(r);
}

}  // namespace

// ===========================================================================
// RED — the decimal fault is a compile error at the constant expression.
// ===========================================================================

// §6.4 / §17.14: the issue's repro — a LOCAL `const` whose initializer
// divides by zero at a `decimal` type.
// RED on the base: the program was ACCEPTED and raised DivideByZeroException
// at run time (exit status 70).
BEZEL_TEST(const_decimal_fault_11500,
           local_const_decimal_div_by_zero_is_refused_spec_17_14) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    const C: decimal := 1.0m / 0.0m;
    Console.WriteLine($"{C}");
    return 0;
  end Main;
end Program;
)",
                                  {"the decimal constant expression `/`",
                                   "DivideByZeroException",
                                   "§17.14"}));
}

// §6.4 / §17.14: the `decimal` OVERFLOW twin — the same rule, the other
// fault §6.4 names ("`decimal` arithmetic raises `OverflowException` on
// overflow and `DivideByZeroException` on division by zero"). The operand is
// `decimal`'s own largest value, spelled as the literal the compiler folds to
// it (stdlib §9.3's `decimal.MaxValue` is 79228162514264337593543950335), so
// the row pins the FAULT and not the spelling of the operand.
// RED on the base: the program was ACCEPTED and raised OverflowException at
// run time (exit status 70).
BEZEL_TEST(const_decimal_fault_11500,
           local_const_decimal_overflow_is_refused_spec_6_4) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    const C: decimal := 79228162514264337593543950335m + 1m;
    Console.WriteLine($"{C}");
    return 0;
  end Main;
end Program;
)",
                                  {"the decimal constant expression `+`",
                                   "OverflowException",
                                   "§17.14"}));
}

// §6.4 / §17.14: the `mod` twin — §6.4's "division by zero" covers the
// `mod` operator too (the class-level const reports it the same way).
// RED on the base: the program was ACCEPTED and raised DivideByZeroException
// at run time (exit status 70).
BEZEL_TEST(const_decimal_fault_11500,
           local_const_decimal_mod_by_zero_is_refused_spec_6_4) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    const C: decimal := 1.0m mod 0.0m;
    Console.WriteLine($"{C}");
    return 0;
  end Main;
end Program;
)",
                                  {"the decimal constant expression `mod`",
                                   "DivideByZeroException",
                                   "§17.14"}));
}
