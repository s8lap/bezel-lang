// Cross-module rows for #11110: a type reference in an imported signature
// carries the identity of its declaration (spec §2.8.3 rule 3, v0.369: "A type
// is identified program-wide by its declaring module name, its qualified type
// name … and its generic arity").
//
// ── THE BUG ────────────────────────────────────────────────────────────────
//
// The artifact carried the NAME of the type only. The importer looked the name
// up in every loaded module, in the order of a hash map, and took the reference
// for a built-in when no module had it. So a built-in `Guid` in a signature
// became the record `Guid` of an unrelated library as soon as the build
// presented that library, and a type parameter named `Range` became the
// built-in. When the reference did stay the built-in, §5.1's conversion check
// skipped a pair in which only one side has a declaration, so the program's own
// record `Guid` was accepted in place of the built-in.
//
// ── ORACLE ─────────────────────────────────────────────────────────────────
//
// `runAotModules`: separately compiled modules linked into one program. A
// running row asserts the exact stdout, a rejected one the §5.1 diagnostic.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

using test::diagnosticMessageContains;
using test::failedAtCompileTimeWithRealLocation;
using test::runAotModules;

constexpr const char* kLibX11110 =
    "module LibX11110; "
    "public record Guid(X: int, Name: string); "
    "public enum DayOfWeek AA, BB; end DayOfWeek;";

constexpr const char* kLib11110 =
    "module Lib11110; "
    "import System; "
    "public record R11110(Id: Guid, N: int); "
    "public class H11110 "
    "  public static method Make(): Guid => Guid.Empty; "
    "  public static method Pair(): R11110 => new R11110(Guid.Empty, 7); "
    "  public static method Day(): DayOfWeek => DayOfWeek.Friday; "
    "end H11110;";

std::string app11110(const std::string& imports, const std::string& decls,
                     const std::string& body) {
    return "module App11110; import System; " + imports + decls +
           "public class C11110 public static method Main(): int " + body +
           " return 0; end Main; end C11110;";
}

}  // namespace

// §2.8.3 rule 3: the issue's repro. A library that the signature does not know
// exports a record `Guid` and an enum `DayOfWeek`; the signature still names the
// built-ins, as a return type and as a record component (the layout of R11110).
BEZEL_TEST(type_reference_identity_11110,
           builtin_is_not_an_unrelated_type_of_its_name_spec_2_8_3) {
    auto r = runAotModules(
        {{"LibX11110", kLibX11110},
         {"Lib11110", kLib11110},
         {"App11110",
          app11110("import Lib11110; import LibX11110; ", "",
                   "Console.WriteLine(H11110.Make().ToString()); "
                   "var p := H11110.Pair(); "
                   "Console.WriteLine($\"{p.Id} {p.N}\"); "
                   "Console.WriteLine(int(H11110.Day()));")}},
        "App11110");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("00000000-0000-0000-0000-000000000000\n"
                                "00000000-0000-0000-0000-000000000000 7\n"
                                "5\n"));
}

// §5.1: the issue's second repro. The program's own record `Guid` is another
// type than the built-in, so there is no conversion between them.
BEZEL_TEST(type_reference_identity_11110,
           builtin_does_not_convert_to_the_programs_own_type_spec_5_1) {
    auto r = runAotModules(
        {{"Lib11110", kLib11110},
         {"App11110",
          app11110("import Lib11110; ",
                   "public record Guid(X: int, Name: string); ",
                   "var u: Guid := H11110.Make(); Console.WriteLine(u.X);")}},
        "App11110");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "not implicitly convertible to the target type (§5.1)"));
}

// §5.1: neither type has a declaration here, and they are still two types.
BEZEL_TEST(type_reference_identity_11110,
           builtin_does_not_convert_to_another_builtin_spec_5_1) {
    auto r = runAotModules(
        {{"Lib11110", kLib11110},
         {"App11110",
          app11110("import Lib11110; ", "",
                   "var u: TimeSpan := H11110.Make(); "
                   "Console.WriteLine(u.ToString());")}},
        "App11110");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "not implicitly convertible to the target type (§5.1)"));
}

// §2.8.3 rule 3 / §2.2 (#10479): two modules export a type of one name, and a
// third module's signatures name each of them. Each reference reaches its own.
BEZEL_TEST(type_reference_identity_11110,
           each_reference_reaches_the_type_of_its_module_10479_spec_2_8_3) {
    const auto lib = [](const std::string& name, const std::string& v) {
        return "module " + name + "; public class Tx public N: int := " + v +
               "; public method Val(): int => N; end Tx;";
    };
    auto r = runAotModules(
        {{"LibA11110", lib("LibA11110", "1")},
         {"LibB11110", lib("LibB11110", "2")},
         {"Mid11110",
          "module Mid11110; import LibA11110; import LibB11110; "
          "public class P11110 "
          "  public static method TakeA(b: LibA11110.Tx): int => b.Val(); "
          "  public static method TakeB(b: LibB11110.Tx): int => b.Val(); "
          "end P11110;"},
         {"App11110",
          app11110("import Mid11110; import LibA11110; import LibB11110; ", "",
                   "using var a := new LibA11110.Tx(); "
                   "using var b := new LibB11110.Tx(); "
                   "Console.WriteLine($\"{P11110.TakeA(a)} {P11110.TakeB(b)}\");")}},
        "App11110");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1 2\n"));
}

// §14.1: a type parameter may be spelled like a built-in. The imported record's
// component `V` has the type of the argument, not the built-in `Range`.
BEZEL_TEST(type_reference_identity_11110,
           type_parameter_named_like_a_builtin_spec_14_1) {
    auto r = runAotModules(
        {{"LibP11110",
          "module LibP11110; "
          "public record Rp11110<Range>(A: int, V: Range, B: int);"},
         {"App11110",
          app11110("import LibP11110; ", "",
                   "var r := new Rp11110<string>(1, \"rr\", 2); "
                   "Console.WriteLine($\"{r.A} {r.V} {r.B}\");")}},
        "App11110");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1 rr 2\n"));
}

}  // namespace bezel::module
