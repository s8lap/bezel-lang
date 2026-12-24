// Regression test for #11349: the complement of an UNSIGNED constant is
// folded at the `int` width, so `~0u` reads as -1 and a `uint`/`byte`/
// `ushort` constant that holds it is refused as "value -1 does not fit its
// declared type" — and, where it is admitted, it holds a value the
// expression does not have at run time.
//
// Spec §6.5 (v0.376): "`~x` is the bitwise complement; for signed types,
// `~x = -(x + 1)`" — and for an UNSIGNED operand the complement is taken
// within the operand's OWN width, so `~0u` is 4294967295 (the `uint`
// complement) and `~0` on a `byte` is 255. §4.2 (v0.376) fixes the widths:
// `byte`/`sbyte` are 8 bits, `short`/`ushort` 16, `int`/`uint` 32,
// `long`/`ulong` 64.
//
// The fold that produced -1 is `sema::foldIntConst` — an AST-only folder, so
// it had no way to know that its operand was a `uint`; the fix gives it the
// operand's type through a resolver and takes the complement at that width.
//
// The rows below are RED on the base compiler (it refuses the `uint`, `byte`
// and `ushort` constants, and reads the `int` one as -1) and GREEN on the
// fix: each constant holds the value the SAME expression has at run time,
// which the `*_matches_run_time` rows check directly.

#include <string>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The program's stdout, trimmed of the trailing newline. Empty when the
// program did not run (a compile reject).
std::string stdoutOf11349(const std::string& prog) {
    auto r = runAot(prog);
    if (!r.ran) return "<did-not-run>";
    std::string out = r.stdoutText;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();
    return out;
}

}  // namespace

// §6.5: `~0u` is the `uint` complement — 4294967295.
BEZEL_TEST(const_unsigned_complement_11349,
           class_level_uint_complement_is_4294967295) {
    BEZEL_EXPECT_EQ(
        stdoutOf11349("module M; "
                      "import System; "
                      "public class K "
                      "  public const A: uint := ~0u; "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.A}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "4294967295");
}

// §6.5 / §4.2: the complement of a `byte` operand is the `byte` one — 255.
BEZEL_TEST(const_unsigned_complement_11349,
           class_level_byte_complement_is_255) {
    BEZEL_EXPECT_EQ(
        stdoutOf11349("module M; "
                      "import System; "
                      "public class K "
                      "  public const Z: byte := 0; "
                      "  public const B: byte := ~Z; "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.B}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "255");
}

// §6.5 / §4.2: the complement of a `ushort` operand is the `ushort` one —
// 65535.
BEZEL_TEST(const_unsigned_complement_11349,
           class_level_ushort_complement_is_65535) {
    BEZEL_EXPECT_EQ(
        stdoutOf11349("module M; "
                      "import System; "
                      "public class K "
                      "  public const Y: ushort := 0; "
                      "  public const C: ushort := ~Y; "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.C}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "65535");
}

// §6.5: a LOCAL `const` folds the same way as the class-level one.
BEZEL_TEST(const_unsigned_complement_11349,
           local_uint_complement_is_4294967295) {
    BEZEL_EXPECT_EQ(
        stdoutOf11349("module M; "
                      "import System; "
                      "public class P "
                      "  public static method Main(): int "
                      "    const A: uint := ~0u; "
                      "    const Z: byte := 0; "
                      "    const B: byte := ~Z; "
                      "    const Y: ushort := 0; "
                      "    const C: ushort := ~Y; "
                      "    Console.WriteLine($\"{A} {B} {C}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "4294967295 255 65535");
}

// §6.5: the folded constant holds the value the expression has at run time.
BEZEL_TEST(const_unsigned_complement_11349,
           complement_matches_run_time) {
    BEZEL_EXPECT_EQ(
        stdoutOf11349("module M; "
                      "import System; "
                      "public class K "
                      "  public const A: uint := ~0u; "
                      "  public const Z: byte := 0; "
                      "  public const B: byte := ~Z; "
                      "  public const Y: ushort := 0; "
                      "  public const C: ushort := ~Y; "
                      "  public static method Main(): int "
                      "    var u: uint := 0u; "
                      "    var b: byte := 0; "
                      "    var s: ushort := 0; "
                      "    Console.WriteLine($\"{K.A = ~u} {K.B = ~b} "
                      "{K.C = ~s}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "True True True");
}

// CONTROL (one of the suite's two): §6.5 — a SIGNED operand's complement is
// `-(x + 1)`, so `~0` is -1. Green on the base; red under a wrong fix that
// takes every complement at an unsigned width.
BEZEL_TEST(const_unsigned_complement_11349,
           signed_complement_is_minus_one) {
    BEZEL_EXPECT_EQ(
        stdoutOf11349("module M; "
                      "import System; "
                      "public class K "
                      "  public const E: int := ~0; "
                      "  public const F: long := ~0L; "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.E} {K.F}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "-1 -1");
}
