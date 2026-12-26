// Regression rows for #11497 (§15.1 / §17.14, v0.377): an inline-array
// SIZE is checked by SEMA, at the size expression — never by LLVM's own
// complaint about the index arithmetic — and a size may name a QUALIFIED
// class const the way it names a plain one.
//
// §15.1 (v0.377), *Size*, QUOTED: "N must be a constant expression of
// integer type (§17.14): integer literals, `const` references, and
// arithmetic on these (e.g., `[BufferSize * 2]byte`) are the common forms.
// N must be greater than zero; `[0]T` is a compile error." §17.14 (v0.377),
// QUOTED: "An evaluation fault — integer or `decimal` overflow, division or
// `mod` by zero, a shift count outside the §6.5 domain — is a compile error
// at the constant expression, never a deferred runtime fault".
//
// THE BUG. An inline-array size is folded OUTSIDE the expression pass (the
// resolver folds a member/module const's size, a field's or a parameter's;
// ExprTC folds a local const's size), so the expression pass never saw the
// size's FAULT. The fold declines a division by zero, and nothing asked
// whether the decline was a fault:
//
//   * a LOCAL's size reached codegen unfolded, and codegen's scalar
//     fallback emitted the size into the element pointer arithmetic, so the
//     compiler died with ITS OWN error — "Invalid indices for GEP pointer
//     type!" + "codegen error: IR verification failed (malformed IR
//     emitted)";
//   * a FIELD's size was SILENTLY accepted: the field's array got ONE
//     element instead of the size's — a wrong memory layout, with no
//     diagnostic at all.
//
// And a size naming a QUALIFIED class const (`[K.N]int`) did not fold at
// all: the shared folder's member-access arm had no resolver, so the size
// stayed unfolded and the same LLVM-internal error appeared.
//
// THE FIX. The size sites ask the PROVEN div-by-zero probe
// (`containsConstDivByZero` with `requireProvenZero`) whether the fold's
// decline was a fault, and report it at the size expression; and the
// resolver's fold resolves a qualified class const (`resolveQualifiedConstMember`)
// so `[K.N]int` folds like `[N]int`.
//
// Cite: language spec §15.1 / §17.14 / §22.12 / §2.7 (v0.377).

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
// separates a program's mere acceptance from a real refusal — and it is
// what separates a real refusal from the compiler's own CRASH (whose
// "diagnostic" is the driver's stderr, with no location).
bool refusedWith(const std::string& program,
                 const std::vector<std::string>& needles) {
    auto r = runAot(program);
    if (r.diagnostics.hasErrors()) {
        for (const std::string& needle : needles)
            if (!diagnosticMessageContains(r, needle.c_str())) return false;
    }
    return bezel::test::failedAtCompileTimeWithRealLocation(r);
}

// The program is ACCEPTED and prints the expected value — EXACTLY. A
// substring test would be vacuous here: every wrong length of that array
// contains a `4` (the digits of the expected one), so only an exact
// comparison tells the sized array from the unsized one.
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
// RED — the size's fault is a compile error at the size expression.
// ===========================================================================

// §15.1 / §17.14: the issue's repro — a size that divides by zero.
// RED on the base: the compiler died with its OWN error ("Invalid indices
// for GEP pointer type!" + "codegen error: IR verification failed"), not
// with a diagnostic about the size.
BEZEL_TEST(inline_array_size_fault_11497,
           local_size_div_by_zero_is_refused_spec_15_1) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class Program
  public static method Main(): int
    const Z: int := 0;
    var a: [Z / 0]int := [0];
    return 0;
  end Main;
end Program;
)",
                                  {"an inline-array size contains a division "
                                   "or modulo by zero",
                                   "§15.1",
                                   "§17.14"}));
}

// §15.1 / §17.14: the same fault in a FIELD's size — the position that was
// SILENTLY wrong (the field's array got one element instead of the size's).
// RED on the base: the program was ACCEPTED and compiled.
BEZEL_TEST(inline_array_size_fault_11497,
           field_size_div_by_zero_is_refused_spec_15_1) {
    BEZEL_EXPECT_TRUE(refusedWith(R"(
module M;
import System;
public class C
  public F: [7 / 0]int;
end C;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)",
                                  {"an inline-array size contains a division "
                                   "or modulo by zero",
                                   "§15.1",
                                   "§17.14"}));
}

// §15.1 / §22.12: a size naming a QUALIFIED class const folds like a size
// naming a plain one — §15.1's Size admits a `const` reference, and a
// qualified `const` reference is a `const` reference like any other
// (§2.7 rule 1 / §22.12).
// RED on the base: the size did not fold, and the compiler died with its own
// error ("Invalid indices for GEP pointer type!").
BEZEL_TEST(inline_array_size_fault_11497,
           qualified_class_const_size_folds_like_a_plain_one_spec_15_1) {
    BEZEL_EXPECT_TRUE(printsExactly(R"(
module M;
import System;
public class K
  public const N: int := 4;
end K;
public class Program
  public static method Main(): int
    var a: [K.N]int := [0, 0, 0, 0];
    Console.WriteLine($"{a.Length}");
    return 0;
  end Main;
end Program;
)",
                                  "4"));
}

// §15.1 / §22.12: the same qualified size in a FIELD's type — the position
// whose unfolded size was SILENTLY wrong (the field's array got no elements
// at all, instead of the size's four).
// RED on the base: the program was ACCEPTED and the field's array had length
// 0.
BEZEL_TEST(inline_array_size_fault_11497,
           qualified_class_const_size_in_a_field_spec_15_1) {
    BEZEL_EXPECT_TRUE(printsExactly(R"(
module M;
import System;
public class K
  public const N: int := 4;
end K;
public class C
  public F: [K.N]int;
end C;
public class Program
  public static method Main(): int
    var c := new C();
    Console.WriteLine($"{c.F.Length}");
    return 0;
  end Main;
end Program;
)",
                                  "4"));
}
