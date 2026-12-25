// Regression test for #11351: an enum member's EXPLICIT value that is a
// constant expression but not a literal was IGNORED — the member took its
// §10.2 implicit number, with no diagnostic.
//
// Spec §10.2 (v0.376): "Values must be compile-time constants (§17.14) of the
// underlying type." §17.14 (v0.376) lists the constant expressions: an
// integer literal; a reference to a constant; a unary or binary operation
// over constants; and the `(if c then a else b)` whose condition and
// branches are constants.
//
// The value was folded from the untyped AST, by a folder that admits integer
// literals and arithmetic over them only. The expression pass now evaluates it
// (ExprTC::computeEnumValues) with the evaluator of a class `const`, after the
// visit that types the operands, checks their accessibility (§13.1) and reports
// an evaluation fault, and stores it on the EnumConstantSymbol for every reader.
//
// The rows are red without the fix, except the one marked CONTROL.

#include <string>

#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The program's stdout, trimmed of the trailing newline. Empty when the
// program did not run (a compile reject).
std::string stdoutOf11351(const std::string& prog) {
    auto r = runAot(prog);
    if (!r.ran) return "<did-not-run>";
    std::string out = r.stdoutText;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r'))
        out.pop_back();
    return out;
}

}  // namespace

// §17.14: the `(if c then a else b)` is a constant expression.
BEZEL_TEST(enum_member_constant_expression_11351,
           if_expression_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E "
                      "  A := (if true then 3 else 4), "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(E.A)} {int(E.B)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "3 1");
}

// §17.14: a reference to a `const` member is a constant expression.
BEZEL_TEST(enum_member_constant_expression_11351,
           class_const_reference_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public class BK "
                      "  public const G: int := 7; "
                      "end BK; "
                      "public enum E "
                      "  A := BK.G, "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(E.A)} {int(E.B)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "7 1");
}

// §10.2: the implicit value continues from the PREVIOUS value, incremented
// by one — so the member after an explicit one follows the explicit one.
BEZEL_TEST(enum_member_constant_expression_11351,
           implicit_value_continues_from_the_explicit_one) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E "
                      "  A := 5, "
                      "  B, "
                      "  C := (if true then 3 else 4), "
                      "  D; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(E.A)} {int(E.B)} "
                      "{int(E.C)} {int(E.D)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "5 6 3 4");
}

// §10.4: `E.NameOf` and `E.FromNameOrNull` read the declared value — the
// name table is built from it.
BEZEL_TEST(enum_member_constant_expression_11351,
           the_name_table_reads_the_declared_value) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E "
                      "  A := (if true then 3 else 4), "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine((case E.FromNameOrNull(\"A\") of "
                      "  null => \"null\", "
                      "  var v => int(v).ToString())); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "3");
}

// §19.6: a constant pattern matches by the identity of the value with the
// member's underlying integer — so the `case` label sees the declared value.
BEZEL_TEST(enum_member_constant_expression_11351,
           the_case_label_sees_the_declared_value) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E "
                      "  A := (if true then 3 else 4), "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    var v: E? := E.FromUnderlyingOrNull(3); "
                      "    Console.WriteLine((case v of "
                      "      null => \"null\", "
                      "      E.A => \"A\", "
                      "      E.B => \"B\", "
                      "      _ => \"other\")); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "A");
}

// §10.2: a value that is NOT a compile-time constant is a compile error at
// the declaration — never the §10.2 implicit number.
BEZEL_TEST(enum_member_constant_expression_11351,
           not_constant_value_is_refused) {
    auto r = runAot("module M; "
                    "import System; "
                    "public enum E "
                    "  A := P.Compute(), "
                    "  B := 1; "
                    "end E; "
                    "public class P "
                    "  public static method Compute(): int => 3; "
                    "  public static method Main(): int "
                    "    return 0; "
                    "  end Main; "
                    "end P;");
    BEZEL_EXPECT_FALSE(r.ran);
    bool saw = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("must be initialized with a compile-time-constant "
                           "expression") != std::string::npos)
            saw = true;
    BEZEL_EXPECT_TRUE(saw);
}

// §17.14: an evaluation fault in a member's value is a compile error at the
// constant expression — never a deferred runtime fault, and never the
// §10.2 implicit number.
BEZEL_TEST(enum_member_constant_expression_11351,
           division_by_zero_value_is_refused) {
    auto r = runAot("module M; "
                    "import System; "
                    "public enum E "
                    "  A := 5 / 0, "
                    "  B := 1; "
                    "end E; "
                    "public class P "
                    "  public static method Main(): int "
                    "    return 0; "
                    "  end Main; "
                    "end P;");
    BEZEL_EXPECT_FALSE(r.ran);
    bool saw = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("division or modulo by zero") != std::string::npos)
            saw = true;
    BEZEL_EXPECT_TRUE(saw);
}

// CONTROL (one of the suite's two): §10.2 — a LITERAL value is honoured as
// it always was. Green on the base; red under a wrong fix that drops the
// literal case.
BEZEL_TEST(enum_member_constant_expression_11351,
           literal_value_is_still_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E "
                      "  A := 5, "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(E.A)} {int(E.B)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "5 1");
}

// fix #11351 (§10.2 / §17.14): a member that names a class `const`
// takes the CONST's value — the value the const's own readers see, and not
// the §10.2 implicit number. The const's value here is an
// `(if …)`.
BEZEL_TEST(enum_member_constant_expression_11351,
           class_const_with_an_if_expression_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public class K "
                      "  public const G: int := (if true then 3 else 4); "
                      "end K; "
                      "public enum E "
                      "  A := K.G, "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(K.G)} {int(E.A)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "3 3");
}

// fix #11351 (§10.2 / §17.14 / §26.5): an INHERITED class `const` is
// found by the SAME lookup the expression `D.G` uses (the base-chain walk),
// so a member that names it takes its value.
BEZEL_TEST(enum_member_constant_expression_11351,
           inherited_class_const_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public class B "
                      "  public const G: int := 7; "
                      "end B; "
                      "public class D : B "
                      "end D; "
                      "public enum E "
                      "  A := D.G, "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(D.G)} {int(E.A)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "7 7");
}

// fix #11351 (§6.5 / §10.2): the const's value is the value the
// EXPRESSION has at run time — the `uint` complement of `~0u` is 4294967295
// (§6.5), not the `int` one (-1), so the member and the const agree.
BEZEL_TEST(enum_member_constant_expression_11351,
           unsigned_class_const_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public class K "
                      "  public const G: uint := ~0u; "
                      "end K; "
                      "public enum E: uint "
                      "  A := K.G, "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{K.G} {uint(E.A)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "4294967295 4294967295");
}

// fix #11351 (§18.3 / §5.1 / §10.2): a CHARACTER literal is a
// constant expression (§17.14) and §5.1's table converts it to every
// integer type — so `A := 'a'` is 97, exactly as `public const N: int := 'a'`
// is 97 at class level. The two constant-declaration sites agree.
BEZEL_TEST(enum_member_constant_expression_11351,
           character_literal_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E "
                      "  A := 'a', "
                      "  B := 1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(E.A)} {int(E.B)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "97 1");
}

// fix #11351 (§10.2 / §17.14): a CYCLE between an enum member and a
// class const (the member names the const, the const names the member) has no
// value: the declaration is REFUSED, with a diagnostic — never a hang and
// never a wrong value.
BEZEL_TEST(enum_member_constant_expression_11351,
           a_cycle_between_an_enum_and_a_const_is_refused) {
    auto r = runAot("module M; "
                    "import System; "
                    "public class K "
                    "  public const G: int := E.A; "
                    "end K; "
                    "public enum E "
                    "  A := K.G, "
                    "  B := 1; "
                    "end E; "
                    "public class P "
                    "  public static method Main(): int "
                    "    return 0; "
                    "  end Main; "
                    "end P;");
    BEZEL_EXPECT_FALSE(r.ran);
    bool saw = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("must be initialized with a compile-time-constant "
                           "expression") != std::string::npos)
            saw = true;
    BEZEL_EXPECT_TRUE(saw);
}

// fix #11351 (§10.2 / §17.14): the value does not depend on the order
// the declarations appear in — the enum here is declared BEFORE the class
// whose const it names.
BEZEL_TEST(enum_member_constant_expression_11351,
           the_value_does_not_depend_on_the_declaration_order) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E "
                      "  A := K.G, "
                      "  B := 1; "
                      "end E; "
                      "public class K "
                      "  public const G: int := 3; "
                      "end K; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(K.G)} {int(E.A)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P;"),
        "3 3");
}


namespace {

// `declarations` and a Main that prints `holes`.
std::string program11351(const std::string& declarations,
                         const std::string& holes) {
    return "module M; import System; " + declarations +
           " public class P public static method Main(): int "
           "Console.WriteLine($\"" + holes + "\"); return 0; end Main; end P;";
}

// The compiler refuses `declarations` with a diagnostic that contains
// `needle`.
bool refused11351(const std::string& declarations, const std::string& needle) {
    const auto r = runAot(program11351(declarations, "x"));
    if (r.ran) return false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return true;
    return false;
}

}  // namespace

// §17.14, §6.5: the value is evaluated under the semantics of the expression at
// run time. An `int` shift stays an `int` shift in a `long` enum.
BEZEL_TEST(enum_member_constant_expression_11351,
           shift_is_evaluated_at_the_type_of_its_left_operand) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351(program11351(
            "public class K public const G: int := 1; end K; "
            "public enum E: long A := K.G << 31, B; end E;",
            "{long(E.A)} {long(E.B)}")),
        "-2147483648 -2147483647");
}

// §17.14, §6.1: `K.G + 1` overflows `int`, whatever the underlying type.
BEZEL_TEST(enum_member_constant_expression_11351,
           overflow_of_the_operand_type_is_refused) {
    BEZEL_EXPECT_TRUE(refused11351(
        "public class K public const G: int := 2147483647; end K; "
        "public enum E: long A := K.G + 1, B; end E;",
        "constant evaluation overflows"));
}

// §10.2, "Sibling constants": `A` is a `uint` in the initializers of
// `enum E: uint`, so its complement is a `uint` too (§6.5).
BEZEL_TEST(enum_member_constant_expression_11351,
           sibling_constant_has_the_underlying_type) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351(program11351(
            "public enum E: uint A := 1, B := ~A, C := ~E.A; end E;",
            "{uint(E.A)} {uint(E.B)} {uint(E.C)}")),
        "1 4294967294 4294967294");
}

// §10.2: "a reference to the constant being declared, or to one declared after
// it, is a compile error" — in the qualified spelling as in the bare one.
BEZEL_TEST(enum_member_constant_expression_11351,
           qualified_forward_reference_is_refused) {
    BEZEL_EXPECT_TRUE(refused11351("public enum E A := E.B, B := 10; end E;",
                                   "contains a forward reference to `B`"));
}

// §13.1: a `private` constant is not accessible from a module-level enum.
BEZEL_TEST(enum_member_constant_expression_11351,
           private_constant_is_refused) {
    BEZEL_EXPECT_TRUE(refused11351(
        "public class K private const G: int := 9; end K; "
        "public enum E A := K.G, B := 1; end E;",
        "`G` is private to type `K`"));
}

// §13.1: nor is a `protected` one.
BEZEL_TEST(enum_member_constant_expression_11351,
           protected_constant_is_refused) {
    BEZEL_EXPECT_TRUE(refused11351(
        "public class K protected const G: int := 9; end K; "
        "public enum E A := K.G, B := 1; end E;",
        "`G` is protected on type `K`"));
}

// §10.2, §25.2: outside its own enum's initializers an enum constant is a value
// of the enum, which has no `+`.
BEZEL_TEST(enum_member_constant_expression_11351,
           arithmetic_on_another_enums_constant_is_refused) {
    BEZEL_EXPECT_TRUE(refused11351(
        "public enum F X := 4; end F; public enum E A := F.X + 1; end E;",
        "operator `+` is not defined for type `F`"));
}

// §10.3: the implicit value after `ulong.MaxValue` does not fit; it was 0.
BEZEL_TEST(enum_member_constant_expression_11351,
           implicit_value_beyond_ulong_is_refused) {
    BEZEL_EXPECT_TRUE(refused11351(
        "public enum E: ulong A := 18446744073709551615, B; end E;",
        "does not fit the underlying type `ulong`"));
}

// §21.10: a local enum is evaluated at its declaration, before the statements
// that read it.
BEZEL_TEST(enum_member_constant_expression_11351,
           local_enum_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351(
            "module M; import System; "
            "public class K public const G: int := 7; end K; "
            "public class P public static method Main(): int "
            "enum E A := K.G, B; end E; "
            "Console.WriteLine($\"{int(E.A)} {int(E.B)}\"); "
            "return 0; end Main; end P;"),
        "7 8");
}

// §10.2 (the qualified `E.A`) and §2.7, *Through nesting*, on a nested enum: the
// enum itself and a static of the enclosing type are reached by bare name.
BEZEL_TEST(enum_member_constant_expression_11351,
           names_of_an_enclosing_type_are_in_scope) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public class C "
                      "  public const N: int := 9; "
                      "  public enum E "
                      "    A := 1, "
                      "    B := E.A + 1, "
                      "    D := N; "
                      "  end E; "
                      "end C; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{int(C.E.B)} {int(C.E.D)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P; "),
        "2 9");
}

// §17.14: `int.MaxValue` is a constant expression.
BEZEL_TEST(enum_member_constant_expression_11351,
           wrapper_constant_value_is_honoured) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E: byte "
                      "  None := 0, "
                      "  Max := byte.MaxValue; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{byte(E.None)} {byte(E.Max)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P; "),
        "0 255");
}

// §6.2: between two constants the literal is tried first; -1 fits no `uint`, so
// the sibling converts to `int`.
BEZEL_TEST(enum_member_constant_expression_11351,
           negative_literal_beside_an_unsigned_sibling_is_an_int) {
    BEZEL_EXPECT_EQ(
        stdoutOf11351("module M; "
                      "import System; "
                      "public enum E: uint "
                      "  A := 5, "
                      "  B := A + -1; "
                      "end E; "
                      "public class P "
                      "  public static method Main(): int "
                      "    Console.WriteLine($\"{uint(E.A)} {uint(E.B)}\"); "
                      "    return 0; "
                      "  end Main; "
                      "end P; "),
        "5 4");
}
