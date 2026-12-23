// Cross-module rows for #11112: a boxed value built-in (Guid, TimeSpan,
// DateTime, DateOnly, TimeOnly) has one runtime type identity in the whole
// program (spec §2.8.3 rule 4, v0.369: "one runtime type identity — `is` tests,
// `catch` clauses, and §19 patterns over values of the instantiation match
// identically regardless of which artifact produced the value or performs the
// test").
//
// ── THE BUG ────────────────────────────────────────────────────────────────
//
// The box's type tag was the module's own local descriptor of the built-in. The
// linker kept one of the box vtables, so a type test in any other module
// compared the tag with a different global and answered False. The module found
// its local descriptor by the NAME of the type, so a user class `Guid` lent its
// own descriptor to the box and `b is Guid` was True for a boxed built-in.
//
// ── ORACLE ─────────────────────────────────────────────────────────────────
//
// `runAotModules`: two or three separately compiled modules linked into one
// program. Every row asserts the exact stdout.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

constexpr const char* kLib11112 =
    "module Lib11112; "
    "import System; "
    "public class H11112 "
    "  public static method IsGuid(o: Object): bool => o is Guid; "
    "  public static method MakeGuid(): Object => Guid.Empty; "
    "  public static method Kind(o: Object): string "
    "    return (case o of Guid => \"guid\", TimeSpan => \"span\", "
    "      DateTime => \"time\", DateOnly => \"date\", TimeOnly => \"clock\", "
    "      _ => \"other\"); "
    "  end Kind; "
    "  public static method Days(o: Object): int "
    "    var t: TimeSpan? := o as TimeSpan; "
    "    if t <> null then return t.Days; end if; "
    "    return -1; "
    "  end Days; "
    "end H11112;";

test::JitResult run11112(const std::string& body, const std::string& decls = "") {
    const std::string app =
        "module App11112; "
        "import System; "
        "import Lib11112; " + decls +
        "class C11112 public static method Main(): int "
        "  " + body + " "
        "  return 0; "
        "end Main; end C11112;";
    return test::runAotModules({{"Lib11112", kLib11112}, {"App11112", app}},
                               "App11112");
}

}  // namespace

// §2.8.3 rule 4 / §12.7: the issue's repro for `is`, and the same question
// asked by a type pattern for each of the five value built-ins.
BEZEL_TEST(value_builtin_box_identity_11112,
           type_test_in_another_module_matches_spec_2_8_3) {
    auto r = run11112(
        "var g: Object := Guid.Empty; "
        "Console.WriteLine(H11112.IsGuid(g)); "
        "Console.WriteLine(H11112.Kind(g)); "
        "var s: Object := TimeSpan.Zero; "
        "Console.WriteLine(H11112.Kind(s)); "
        "var t: Object := new DateTime(2020, 1, 2); "
        "Console.WriteLine(H11112.Kind(t)); "
        "var d: Object := new DateOnly(2020, 1, 2); "
        "Console.WriteLine(H11112.Kind(d)); "
        "var c: Object := new TimeOnly(1, 2, 3); "
        "Console.WriteLine(H11112.Kind(c));");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("True\nguid\nspan\ntime\ndate\nclock\n"));
}

// §12.7: `as` in the library binds the value that the program boxed.
BEZEL_TEST(value_builtin_box_identity_11112,
           as_in_another_module_binds_the_value_spec_12_7) {
    auto r = run11112(
        "var s: Object := TimeSpan.FromDays(3); "
        "Console.WriteLine(H11112.Days(s));");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// §2.8.3 rule 3: the program's own class `Guid` and the built-in are two types.
// A boxed built-in is not an instance of the class, in either module.
BEZEL_TEST(value_builtin_box_identity_11112,
           user_class_of_the_same_name_is_another_type_spec_2_8_3) {
    auto r = run11112(
        "var b := H11112.MakeGuid(); "
        "Console.WriteLine(b is Guid); "
        "Console.WriteLine(H11112.IsGuid(b)); "
        "var u: Object := new Guid(); "
        "Console.WriteLine(u is Guid); "
        "Console.WriteLine(H11112.IsGuid(u));",
        "public class Guid public N: int := 1; end Guid; ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nTrue\nTrue\nFalse\n"));
}

}  // namespace bezel::module
