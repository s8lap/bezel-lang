// Regression tests for #10645: a `CompareTo` call over a BARE TYPE PARAMETER
// whose type argument is `decimal` does not lower at all.
//
// Spec §14.2 (v0.361): "the body cannot tell whether T was satisfied by a
// class, a record, an enum, an interface, a primitive, or another type
// parameter, and does not need to" — the body spells `e.CompareTo(o)` and the
// instantiation binds `T := decimal`.
//
// Spec §4.4 (v0.361): `decimal` is an Exact representation of finite decimal
// fractions, and its ORDER is defined — the runtime's `bz_decimal_cmp` is the
// arbiter (it aligns the two scales before comparing the mantissas, so it
// answers exactly -1 / 0 / 1). So `D<decimal>(12.5m, 13.5m)` answers -1.
//
// stdlib §9.3 (v0.361): `Decimal: IComparable<decimal>, IEquatable<decimal>`
// — the conformance EXISTS, so the call is well-formed at the bound.
//
// BEFORE THE FIX the call reached no lowering at all: the primitive
// `CompareTo` fast path admits the SCALAR primitives only
// (`isSignedInt || isUnsignedInt || isFP`), and `decimal` is none of them
// (§4.4: a 128-bit `{i32 x 4}` struct, not an LLVM integer or float), while
// the builtin value-class block that lowers the DIRECT spelling
// (`d.CompareTo(x)` with `d: decimal`) reads the receiver's STATIC type —
// and a receiver typed as a bare type parameter names no instantiation. The
// call therefore degraded to a zero/null return value (the internal #2491
// diagnostic) and the enclosing expression answered 0 where the ordering says
// -1.
//
// MEASURED on r30-c1 @ bf5c91360fde60911efdff76cc1cf74793d90f97:
//
//   $ build/bezelc -o p.elf p.bzl
//   p.bzl:4:12: warning: internal: return-value expression failed to lower to
//   a value (degraded to a zero/null return value) — #2491
//   $ ./p.elf
//   0                     ; the answer should be -1 (12.5m < 13.5m)
//
// THE FIX. The receiver's CONCRETE type is restated for the duration of the
// call's lowering (the #7086 mechanism, one line wider), so the builtin
// value-class block lowers the decimal case exactly as it lowers the direct
// spelling: the same `bz_decimal_cmp` arbiter, the same spill shape, ONE
// lowering for the rule.
//
// per §14.2, §4.4, stdlib §9.3, v0.361, #10645

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program ran to completion: it compiled, the toolchain was NOT skipped
// (a skip must fail the row, not pass it silently), it exited normally with
// the program's own exit code, and it printed exactly the expected output.
void expectOutput(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The issue's literal repro, with the generic method the issue spells.
const char* kIssueRepro =
    "module M;\n"
    "public class Prog\n"
    "  static method D<T>(e: T, o: T): int where T: IComparable<T>\n"
    "    return e.CompareTo(o);\n"
    "  end D;\n"
    "  public static method Main()\n"
    "    Console.WriteLine(D<decimal>(12.5m, 13.5m));\n"
    "  end Main;\n"
    "end Prog;\n";

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
//
// §4.4 (v0.361): 12.5m < 13.5m, so the ordering is -1. Before the fix the
// program answered 0 (the degraded zero/null return value).
BEZEL_TEST(compare_to_over_type_parameter_at_decimal_10645,
           issue_repro_compare_to_over_type_parameter_at_decimal) {
    auto r = runAot(std::string(kIssueRepro));
    expectOutput(r, 0, "-1\n");
}

// ── THE THREE ORDERINGS ──────────────────────────────────────────────────────
//
// §4.4 (v0.361): the ordering is negative if self < other, zero if equal, and
// positive if self > other — the runtime's `bz_decimal_cmp` answers exactly
// -1 / 0 / 1 (it aligns the two scales before comparing the mantissas). The
// degraded zero answers 0 for all three, so only the first distinguishes them.
BEZEL_TEST(compare_to_over_type_parameter_at_decimal_10645,
           issue_repro_decimal_ordering_answers_minus_one_zero_and_one) {
    auto r = runAot(
        "module M;\n"
        "public class Prog\n"
        "  static method D<T>(e: T, o: T): int where T: IComparable<T>\n"
        "    return e.CompareTo(o);\n"
        "  end D;\n"
        "  public static method Main()\n"
        "    Console.WriteLine(D<decimal>(12.5m, 13.5m));\n"
        "    Console.WriteLine(D<decimal>(13.5m, 12.5m));\n"
        "    Console.WriteLine(D<decimal>(12.5m, 12.5m));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectOutput(r, 0, "-1\n1\n0\n");
}

// ── THE ORDER IS SCALE-INVARIANT ─────────────────────────────────────────────
//
// §4.4 (v0.361): `bz_decimal_cmp` aligns the two scales before comparing the
// mantissas, so `12.50m` and `12.5m` are the SAME value and the ordering is
// 0, and `1.0m` and `1.00m` are the same value too. The third pair differs
// only in the scale AND in the value, so it answers -1: a comparison that
// compared the raw representations instead of the aligned values would answer
// non-zero for the first two pairs.
//
// The third line is what makes this row RED on the base: the base's degraded
// zero answers 0 for it, so a row of the two equal pairs alone would be green
// on the base and would pin nothing.
BEZEL_TEST(compare_to_over_type_parameter_at_decimal_10645,
           issue_repro_decimal_ordering_is_scale_invariant) {
    auto r = runAot(
        "module M;\n"
        "public class Prog\n"
        "  static method D<T>(e: T, o: T): int where T: IComparable<T>\n"
        "    return e.CompareTo(o);\n"
        "  end D;\n"
        "  public static method Main()\n"
        "    Console.WriteLine(D<decimal>(12.50m, 12.5m));\n"
        "    Console.WriteLine(D<decimal>(1.0m, 1.00m));\n"
        "    Console.WriteLine(D<decimal>(12.50m, 13.5m));\n"
        "  end Main;\n"
        "end Prog;\n");
    expectOutput(r, 0, "0\n0\n-1\n");
}
