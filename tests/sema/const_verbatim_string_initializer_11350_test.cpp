// Regression test for #11350: a VERBATIM string is a string literal, but the
// const-initializer check did not admit it, so `public const A: string :=
// @"a\b";` was refused as "not a compile-time-constant expression" although
// the ordinary spelling of the same string was admitted.
//
// Spec §18.6 (v0.376): the `@` prefix on a string literal suppresses escape
// processing — it is a LITERAL, not a different kind of expression. §17.14
// (v0.376) admits "string literals" as constant expressions, and §22.12
// (v0.376) admits "a literal, an operation on constants, or a reference to
// another const or enum constant" as a const initializer.
//
// The check that refused it is `ExprTC::isConstInitExpr` — its literal arm
// listed `ast::StringLiteralExpr` but not `ast::VerbatimStringExpr`.
//
// The rows below are RED on the base compiler (it refuses every one of them)
// and GREEN on the fix.

#include <string>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The program's stdout, trimmed of the trailing newline. Empty when the
// program did not run (a compile reject).
std::string stdoutOf11350(const std::string& prog) {
    auto r = runAot(prog);
    if (!r.ran) return "<did-not-run>";
    std::string out = r.stdoutText;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();
    return out;
}

}  // namespace

// §18.6 / §17.14: a verbatim string is a constant expression.
BEZEL_TEST(const_verbatim_string_initializer_11350,
           class_level_verbatim_string_const_is_admitted) {
    BEZEL_EXPECT_EQ(
        stdoutOf11350("module M; "
                      "import System; "
                      "public class K "
                      "  public const A: string := @\"a\\b\"; "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.A}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "a\\b");
}

// §22.12: another constant naming the verbatim one is admitted too.
BEZEL_TEST(const_verbatim_string_initializer_11350,
           another_const_naming_a_verbatim_string_is_admitted) {
    BEZEL_EXPECT_EQ(
        stdoutOf11350("module M; "
                      "import System; "
                      "public class K "
                      "  public const A: string := @\"x\"; "
                      "  public const C: string := A; "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.A} {K.C}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "x x");
}

// §22.5: a verbatim string is admitted as a parameter's default value.
BEZEL_TEST(const_verbatim_string_initializer_11350,
           verbatim_string_is_admitted_as_a_default_argument) {
    BEZEL_EXPECT_EQ(
        stdoutOf11350("module M; "
                      "import System; "
                      "public class K "
                      "  public static method M(x: string := @\"d\\e\"): int "
                      "    Console.WriteLine($\"{x}\"); "
                      "    return 0; "
                      "  end M; "
                      "  public static method Main(): int "
                      "    M(); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "d\\e");
}

// CONTROL (one of the suite's two): §18.6 — the ORDINARY spelling of the
// same string stays admitted, and holds the same characters. Green on the
// base; red under a wrong fix that admits the verbatim spelling but drops
// the ordinary one.
BEZEL_TEST(const_verbatim_string_initializer_11350,
           ordinary_string_const_is_still_admitted) {
    BEZEL_EXPECT_EQ(
        stdoutOf11350("module M; "
                      "import System; "
                      "public class K "
                      "  public const A: string := \"a\\\\b\"; "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.A}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end K;"),
        "a\\b");
}
