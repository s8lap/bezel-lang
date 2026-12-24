// §2.8.2 / §17.14 / §22.5 / §22.10 / §22.12 (v0.376): a constant that crosses a
// module boundary as metadata text: a literal as written, any other constant
// expression as its finished value. The importer reads the text by the literal's
// own type and converts it to the declared type (§5.1); a text it does not read
// completely is an error. A decimal default was read as an integer (`1.25m` gave
// 1), and a value at a nullable parameter had no tag (an internal error).

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::runAotModules;

namespace {

// Builds `library` (module OLib) and a program whose `Main` runs `statements`.
void expectPrints(const std::string& library, const std::string& statements,
                  const std::string& expected) {
    const auto r = runAotModules(
        {{"OLib", "module OLib; import System; " + library},
         {"M",
          "module M; import System; import OLib; "
          "public class Program "
          "public static method Main(): int " + statements +
          "return 0; "
          "end Main; "
          "end Program; "}},
        "M");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

struct Default {
    const char* type;
    const char* value;
    const char* prints;
};

// Reads a constant of each initializer, and a constant of the importer that
// names it.
void expectConstants(const std::vector<Default>& constants) {
    std::string library, importer, statements, expected;
    for (std::size_t i = 0; i < constants.size(); ++i) {
        const std::string name = "V" + std::to_string(i);
        library += std::string("public const ") + name + ": " +
                   constants[i].type + " := " + constants[i].value + "; ";
        importer += std::string("public const ") + name + ": " +
                    constants[i].type + " := L." + name + "; ";
        statements += "Console.WriteLine($\"{L." + name + "} {I." + name + "}\"); ";
        expected += std::string(constants[i].prints) + " " +
                    constants[i].prints + "\n";
    }
    const auto r = runAotModules(
        {{"OLib",
          "module OLib; import System; "
          "public class K "
          "public const T: bool := true; "
          "public const F: bool := false; "
          "public const N: int := 7; "
          "public const Half: double := 0.5; "
          "public const Dec: decimal := 2.50m; "
          "public const S: string := \"lib\"; "
          "end K; "
          "public class L " + library + "end L; "},
         {"M",
          "module M; import System; import OLib; "
          "public class I " + importer + "end I; "
          "public class Program "
          "public static method Main(): int " + statements +
          "return 0; "
          "end Main; "
          "end Program; "}},
        "M");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}

const char* const kConstants =
    "public enum Color Red, Green, Blue; end Color; "
    "public class K "
    "public const Dec: decimal := 2.75m; "
    "public const Neg: decimal := -2.75m; "
    "public const Whole: decimal := 1 + 2; "
    "public const Flt: float := 0.1f; "
    "public const Rounded: float := 16777217; "
    "public const Big: uint := 4000000001u; "
    "public const All: ulong := ~0UL; "
    "public const Copy: double := K.Flt; "
    "public const Half: double := -0.5; "
    "public const Three: int := 3; "
    "end K; ";

// Omits an argument of each default in every kind of callee: a method, an
// extension method, a constructor, a primary constructor, and a method and a
// constructor of a generic class.
void expectDefaults(const std::vector<Default>& defaults) {
    std::string params, holes, expected;
    for (std::size_t i = 0; i < defaults.size(); ++i) {
        const std::string name = "p" + std::to_string(i);
        if (i) params += ", ", holes += " ", expected += " ";
        params += name + ": " + defaults[i].type + " := " + defaults[i].value;
        holes += "{" + name + "}";
        expected += defaults[i].prints;
    }
    const std::string text = "$\"" + holes + "\"";
    const std::string library =
        std::string(kConstants) +
        "public class A "
        "public static method M(" + params + "): string => " + text + "; "
        "end A; "
        "public extension int "
        "public method Ext(" + params + "): string => " + text + "; "
        "end extension; "
        "public class C "
        "public V: string; "
        "public constructor(" + params + ") this.V := " + text + "; "
        "end constructor; "
        "end C; "
        "public class P(" + params + ") "
        "public method S(): string => " + text + "; "
        "end P; "
        "public class G<T> "
        "public V: string; "
        "public constructor(k: T, " + params + ") this.V := " + text + "; "
        "end constructor; "
        "public static method M(" + params + "): string => " + text + "; "
        "end G; ";
    std::string all;
    for (int i = 0; i < 6; ++i) all += expected + "\n";
    expectPrints(library,
                 "Console.WriteLine(A.M()); "
                 "Console.WriteLine((1).Ext()); "
                 "Console.WriteLine(new C().V); "
                 "Console.WriteLine(new P().S()); "
                 "Console.WriteLine(G<int>.M()); "
                 "Console.WriteLine(new G<int>(1).V); ",
                 all);
}

}  // namespace

// §4.4: a `decimal` literal, in every form of the grammar (A.1).
BEZEL_TEST(xmod_constant_text, decimal_default_spec_4_4) {
    expectDefaults({{"decimal", "1.25m", "1.25"},
                    {"decimal", "-1.75m", "-1.75"},
                    {"decimal", "1.5e-3m", "0.0015"},
                    {"decimal", "1_000.5m", "1000.5"},
                    {"decimal", "79228162514264337593543950335m",
                     "79228162514264337593543950335"}});
}

// §5.1: `S` converts to `T?` through `T`.
BEZEL_TEST(xmod_constant_text, nullable_decimal_default_spec_5_1) {
    expectDefaults({{"decimal?", "1.25m", "1.25"},
                    {"decimal?", "-0.1m", "-0.1"},
                    {"decimal?", "1e2m", "100"},
                    {"decimal?", "-7", "-7"},
                    {"decimal?", "5000000000L", "5000000000"},
                    {"decimal?", "18446744073709551615UL", "18446744073709551615"}});
}

// §5.1: a `char` converts to a numeric type by its code; it read 0.
BEZEL_TEST(xmod_constant_text, char_default_at_a_number_spec_5_1) {
    expectDefaults({{"int", "'z'", "122"},
                    {"double", "'z'", "122"},
                    {"decimal", "'z'", "122"},
                    {"long?", "'z'", "122"},
                    {"double?", "'z'", "122"},
                    {"decimal?", "'z'", "122"}});
}

// §4.3: a `float` literal is rounded to `float`, then widened; an integer
// literal in another base is an integer; a negative literal crosses.
BEZEL_TEST(xmod_constant_text, binary_float_default_spec_4_3) {
    expectDefaults({{"double", "0.1f", "0.10000000149011612"},
                    {"double", "-0.5", "-0.5"},
                    {"double", "-2.5e-3", "-0.0025"},
                    {"float", "0b101", "5"},
                    {"double?", "0.1f", "0.10000000149011612"},
                    {"double?", "0b11", "3"},
                    {"double?", "9007199254740993L", "9007199254740992"},
                    {"float?", "-0.5f", "-0.5"}});
}

// §22.5: the other literals at a nullable parameter.
BEZEL_TEST(xmod_constant_text, nullable_default_spec_22_5) {
    expectDefaults({{"int?", "-2147483647", "-2147483647"},
                    {"long?", "-9223372036854775807L", "-9223372036854775807"},
                    {"ulong?", "18446744073709551615UL", "18446744073709551615"},
                    {"byte?", "200", "200"},
                    {"char?", "'x'", "x"},
                    {"bool?", "true", "True"},
                    {"string?", "\"a b\"", "a b"},
                    {"string", "@\"c:\\d\"", "c:\\d"},
                    {"int?", "null", "null"}});
}

// §17.14: a reference to a constant has the type of the constant.
BEZEL_TEST(xmod_constant_text, constant_reference_default_spec_17_14) {
    expectDefaults({{"decimal", "K.Dec", "2.75"},
                    {"decimal", "K.Neg", "-2.75"},
                    {"double", "K.Flt", "0.10000000149011612"},
                    {"double", "K.Rounded", "16777216"},
                    {"long?", "K.Big", "4000000001"},
                    {"ulong", "K.All", "18446744073709551615"}});
}

// §22.5 / §10: an enum constant was not carried, so the omission was refused.
BEZEL_TEST(xmod_constant_text, enum_default_spec_22_5) {
    const std::string text = "$\"{int(c)} {int(d ?? Color.Red)}\"; ";
    const std::string params = "(c: Color := Color.Green, d: Color? := Color.Blue)";
    expectPrints(
        std::string(kConstants) +
        "public class A "
        "public static method M" + params + ": string => " + text +
        "end A; "
        "public class C "
        "public V: string; "
        "public constructor" + params + " this.V := " + text +
        "end constructor; "
        "end C; "
        "public class P" + params + " "
        "public method S(): string => " + text +
        "end P; ",
        "Console.WriteLine(A.M()); "
        "Console.WriteLine(new C().V); "
        "Console.WriteLine(new P().S()); ",
        "1 2\n1 2\n1 2\n");
}

// §10.2: the values of an enum are those of its own module: negative, computed,
// taken from an earlier constant by its bare or qualified name. An importer read
// 0 for each that is not a literal, and omitting such a default was refused.
BEZEL_TEST(xmod_constant_text, enum_value_spec_10_2) {
    expectPrints(
        "public enum Lv None := -1, Low, High := (Low + 5) * 2, "
        "Same := High, Next := Lv.High + 1, Last; end Lv; "
        "public class A "
        "public static method M(a: Lv := Lv.None, b: Lv := Lv.High, "
        "c: Lv? := Lv.Same, d: Lv := Lv.Next, e: Lv? := Lv.Last): string => "
        "$\"{int(a)} {int(b)} {int(c ?? a)} {int(d)} {int(e ?? a)}\"; "
        "end A; "
        "public class P(p: Lv := Lv.Next) "
        "public method S(): int => int(p); "
        "end P; ",
        "Console.WriteLine(A.M()); "
        "Console.WriteLine(A.M(Lv.None, Lv.High, Lv.Same, Lv.Next, Lv.Last)); "
        "Console.WriteLine(new P().S()); ",
        "-1 10 10 11 12\n-1 10 10 11 12\n11\n");
}

// §22.5 / §10.2, a control: the importer reads the values of an enum that is not
// over `int` wrongly (#11314), so omitting such a default stays refused. Red when
// a primary constructor carries the default as source text: `new P(1)` read 1.
BEZEL_TEST(xmod_constant_text, byte_enum_default_is_not_misread_spec_22_5) {
    const auto r = runAotModules(
        {{"OLib",
          "module OLib; import System; "
          "public enum Small: byte A := 4, B := 7; end Small; "
          "public class P(k: int, e: Small := Small.B) "
          "public method S(): int => int(e); "
          "end P; "},
         {"M",
          "module M; import System; import OLib; "
          "public class Program "
          "public static method Main(): int "
          "Console.WriteLine(new P(1).S()); "
          "return 0; "
          "end Main; "
          "end Program; "}},
        "M");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "`new P`: required parameter `e` is not supplied"));
}

// §22.12: an imported constant read where its initializer is negative, folds, or
// names another constant; each read 0.
BEZEL_TEST(xmod_constant_text, imported_const_read_spec_22_12) {
    expectPrints(
        std::string(kConstants),
        "Console.WriteLine($\"{K.Dec} {K.Neg} {K.Whole} {K.Copy} {K.Half} {K.All}\"); ",
        "2.75 -2.75 3 0.10000000149011612 -0.5 18446744073709551615\n");
}

// §17.14, §3.5, §4.3.1, §4.6: a `bool` constant expression crosses as its value.
// The importer has no expression to evaluate: it read False for every one of
// them, right only where the value is `false`.
BEZEL_TEST(xmod_constant_text, bool_expression_value_spec_17_14) {
    expectConstants({{"bool", "not true", "False"},
                     {"bool", "not K.T", "False"},
                     {"bool", "true and false", "False"},
                     {"bool", "false or false", "False"},
                     {"bool", "1 > 2", "False"},
                     {"bool", "K.N > 100", "False"},
                     {"bool", "K.N <> 7", "False"},
                     {"bool", "\"a\" = \"b\"", "False"},
                     {"bool", "1.5 > 2.5", "False"},
                     {"bool", "'a' = 'b'", "False"},
                     {"bool", "(if K.T then false else true)", "False"},
                     {"bool", "not K.F", "True"},
                     {"bool", "K.N = 7 and K.T", "True"},
                     {"bool", "K.F or 1 <= 1", "True"},
                     {"bool", "K.S = \"lib\"", "True"},
                     {"bool", "\"B\" < \"a\"", "True"},
                     {"bool", "\"ab\" > \"a\"", "True"},
                     {"bool", "K.Half < 1", "True"},
                     {"bool", "0.1f <> 0.1", "True"},
                     {"bool", "K.Dec = 2.5m", "True"},
                     {"bool", "'a' < 'b'", "True"}});
}

// §17.14, §6.1, §6.5: a number whose expression names a constant, chooses a
// branch, or is not an integer.
BEZEL_TEST(xmod_constant_text, number_expression_value_spec_17_14) {
    expectConstants({{"int", "K.N - 7", "0"},
                     {"int", "K.N mod 7", "0"},
                     {"int", "(if true then 0 else 1)", "0"},
                     {"double", "1.5 - 1.5", "0"},
                     {"int", "K.N + 1", "8"},
                     {"int", "-K.N", "-7"},
                     {"int", "(if K.T then 3 else 1)", "3"},
                     {"long", "K.N * 2L", "14"},
                     {"int", "1 << 31", "-2147483648"},
                     {"double", "K.Half + 0.1", "0.6"},
                     {"double", "1.0e308 * 10.0", "Infinity"},
                     {"float", "0.5f * 3.0f", "1.5"},
                     {"decimal", "K.Dec * 2 - 0.01m", "4.99"}});
}

// §17.14, §17.9: `+` on strings, `nameof`, and a chosen string or character.
BEZEL_TEST(xmod_constant_text, string_expression_value_spec_17_14) {
    expectConstants({{"string", "\"a\" + \"b\"", "ab"},
                     {"string", "K.S + \"\\\"\" + nameof(K.S)", "lib\"S"},
                     {"string", "\"\xC3\xA9\" + \"\xF0\x9F\x98\x80\"",
                      "\xC3\xA9\xF0\x9F\x98\x80"},
                     {"string", "(if K.T then \"yes\" else \"no\")", "yes"},
                     {"char", "(if K.F then 'x' else '\\'')", "'"}});
}

// §22.5, §17.14: the same values where an argument is omitted.
BEZEL_TEST(xmod_constant_text, expression_default_spec_22_5) {
    expectDefaults({{"int", "K.Three + 1", "4"},
                    {"int?", "-K.Three", "-3"},
                    {"sbyte?", "-128", "-128"},
                    {"bool", "K.Three > 2", "True"},
                    {"double", "K.Half / 4.0", "-0.125"},
                    {"double", "double.NaN", "NaN"},
                    {"decimal", "K.Dec + 1", "3.75"},
                    {"string", "nameof(K) + \"!\"", "K!"}});
}

// §15.4 / §5.1: the elements of an imported collection-literal default.
BEZEL_TEST(xmod_constant_text, collection_literal_elements_spec_15_4) {
    expectPrints(
        "import System.Collections.Generic; "
        "public class A "
        "public static method D(a: Array<decimal> := [1.25m, -1.5m, 3]): string "
        "=> $\"{a[0]} {a[1]} {a[2]}\"; "
        "public static method F(a: Array<double> := [0.1f, 'z', -0.5]): string "
        "=> $\"{a[0]} {a[1]} {a[2]}\"; "
        "end A; "
        "public class G<T> "
        "public V: string; "
        "public constructor(k: T, a: Array<decimal> := [1.25m, -1.5m, 3]) "
        "this.V := $\"{a[0]} {a[1]} {a[2]}\"; "
        "end constructor; "
        "end G; ",
        "Console.WriteLine(A.D()); "
        "Console.WriteLine(A.F()); "
        "Console.WriteLine(new G<int>(1).V); ",
        "1.25 -1.5 3\n0.10000000149011612 122 -0.5\n1.25 -1.5 3\n");
}
