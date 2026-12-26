// Regression rows for #11499 (§6.1 / §6.2 / §17.14 / §15.1, v0.377): a
// constant expression whose `+`, `-` or `*` OVERFLOWS is a compile error AT
// the constant expression — never a deferred run-time fault.
//
// §6.1 (v0.377), QUOTED: "Operators `+`, `-`, `*`, `/`, `mod`, unary `-`,
// `++`, and `--` on integer types are checked for overflow. An operation
// whose mathematical result is not representable in the result type raises
// `OverflowException`." §17.14 (v0.377), QUOTED: "A constant expression is
// evaluated at compile time under the same semantics the expression has at
// run time … An evaluation fault — integer or `decimal` overflow, division
// or `mod` by zero, a shift count outside the §6.5 domain — is a compile
// error at the constant expression, never a deferred runtime fault".
//
// THE BUG. The shared constant folder (`src/sema/ConstFold.cpp`,
// `foldIntConst`) computed `+`, `-` and `*` in the HOST's signed
// `long long`, with no check: the host's arithmetic is UNDEFINED on an
// overflow, and the value that came out was the wrapped one. A `long`
// constant whose initializer overflowed was therefore ACCEPTED — the
// declaration's own range check admits any 64-bit pattern at `long` — and
// the program raised `OverflowException` at RUN time (measured: exit status
// 70), the deferred runtime fault §17.14 forbids. The `ulong` spelling was
// the same.
//
// The `int` and `uint` spellings were refused already, but by the
// DECLARATION's range check against the DECLARED type ("const `R` initializer
// value 2147483648 does not fit its declared type"), and the narrow types'
// overflow is the declaration's business — those diagnostics are unchanged.
//
// THE FIX. The folder computes the result EXACTLY (in `__int128` magnitudes,
// which cannot overflow for 64-bit operands) and DECLINES a result the
// 64-bit carrier cannot hold — a faulting expression has no value to carry —
// and the typed folder (`ExprTC::checkConstEvalFault`, which evaluates in
// `__int128` and never traps) reports the fault at the constant expression.
// The inline-array size is folded OUTSIDE the expression pass, so it has its
// own probe (`containsConstArithOverflow`), the sibling of #11461's
// `containsConstDivOverflow`.
//
// Cite: language spec §6.1 / §6.2 / §17.14 / §15.1 (v0.377).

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
// RED — the overflow is a compile error at the constant expression.
// ===========================================================================

// §6.1 / §17.14: a CLASS-level `const` whose initializer overflows `long`.
// The mathematical result is 2^63, which no `long` holds.
// RED on the base: the program was ACCEPTED and raised OverflowException at
// run time (exit status 70).
BEZEL_TEST(const_arith_overflow_11499,
           class_const_long_overflow_is_refused_spec_6_1) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class C
  public const R: long := 9223372036854775807L + 1;
end C;
public class Program
  public static method Main(): int
    Console.WriteLine($"{C.R}");
    return 0;
  end Main;
end Program;
)",
                                  {"constant evaluation overflows",
                                   "`9223372036854775807 + 1`",
                                   "outside `long`'s range",
                                   "§6.1"}));
}

// §6.1 / §17.14: the LOCAL `const` twin faults the same way — the rule is
// the rule's, not the declaration form's.
// RED on the base: the program was ACCEPTED and raised OverflowException at
// run time.
BEZEL_TEST(const_arith_overflow_11499,
           local_const_long_overflow_is_refused_spec_17_14) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    const R: long := 9223372036854775807L + 1;
    Console.WriteLine($"{R}");
    return 0;
  end Main;
end Program;
)",
                                  {"constant evaluation overflows",
                                   "`9223372036854775807 + 1`",
                                   "outside `long`'s range",
                                   "§6.1"}));
}

// §6.1 / §17.14: the INFERRED local `const` — the declaration form is not
// what decides the rule, and the inferred form takes a different path
// through the declaration's own range check.
// RED on the base: the program was ACCEPTED and raised OverflowException at
// run time.
BEZEL_TEST(const_arith_overflow_11499,
           inferred_local_const_long_overflow_is_refused_spec_17_14) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    const R := 9223372036854775807L + 1;
    Console.WriteLine($"{R}");
    return 0;
  end Main;
end Program;
)",
                                  {"constant evaluation overflows",
                                   "`9223372036854775807 + 1`",
                                   "outside `long`'s range",
                                   "§6.1"}));
}

// §6.1 / §17.14: the `ulong` spelling — `ulong`'s OWN range is the one the
// operation is checked against (§6.1), and 2^64 is outside it. The `ulong`
// literal's value is the UNSIGNED reading of the folder's 64-bit carrier
// (§4.2's `ulong` range reaches 2^64 − 1, which no signed carrier holds).
// RED on the base: the program was ACCEPTED and raised OverflowException at
// run time.
BEZEL_TEST(const_arith_overflow_11499,
           class_const_ulong_overflow_is_refused_spec_6_1) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class C
  public const R: ulong := 18446744073709551615UL + 1UL;
end C;
public class Program
  public static method Main(): int
    Console.WriteLine($"{C.R}");
    return 0;
  end Main;
end Program;
)",
                                  {"constant evaluation overflows",
                                   "`18446744073709551615 + 1`",
                                   "outside `ulong`'s range",
                                   "§6.1"}));
}

// §15.1 / §17.14: an inline-array SIZE whose initializer overflows. The
// size is folded OUTSIDE the expression pass (the resolver folds a
// member/module const's size; ExprTC folds a local const's size), so the
// fault is reported at the size expression by the size's own site.
// RED on the base: the program was refused, but with the WRONG diagnostic —
// "an inline-array size must be greater than zero", read off the WRAPPED
// value the folder's unchecked arithmetic produced.
BEZEL_TEST(const_arith_overflow_11499,
           inline_array_size_overflow_is_refused_spec_15_1) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    var a: [9223372036854775807L + 1]int := [0];
    Console.WriteLine($"{a.Length}");
    return 0;
  end Main;
end Program;
)",
                                  {"an inline-array size overflows",
                                   "not representable",
                                   "§6.1"}));
}
