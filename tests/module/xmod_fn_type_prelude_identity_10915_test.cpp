// Cross-module rows for #10915: a function type that names a prelude type
// (`DayOfWeek`) is ONE type in every module. Spec §12.7 *Function-typed
// targets* (v0.368): `o is (A) -> B` succeeds exactly when the function value's
// own type is identical to the target's; §2.8.3 rule 3: a type's identity is
// program-wide.
//
// ── THE BUG ────────────────────────────────────────────────────────────────
//
// A function value's run-time descriptor is named from the spelling of its
// type. A prelude type is injected into every module under that module's name,
// and this spelling kept the name, so the exporting and the testing module
// minted two descriptors: `is` answered False and `as` null across the
// boundary.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

constexpr const char* kLib10915 =
    "module Lib10915; "
    "import System; "
    "public class F10915 "
    "  public static method Param(): Object "
    "    return lambda(d: DayOfWeek) => 7; "
    "  end Param; "
    "  public static method Result(): Object "
    "    var f: () -> DayOfWeek := lambda() => DayOfWeek.Friday; "
    "    return f; "
    "  end Result; "
    "  public static method Inside(): Object "
    "    return lambda(d: Array<DayOfWeek>, e: DayOfWeek?) => 1; "
    "  end Inside; "
    "  public static method Nested(): Object "
    "    return lambda(g: (DayOfWeek) -> int) => 1; "
    "  end Nested; "
    "end F10915;";

test::JitResult run10915(const std::string& body) {
    const std::string app =
        "module App10915; "
        "import System; "
        "import Lib10915; "
        "class C10915 public static method Main(): int "
        "  " + body + " "
        "  return 0; "
        "end Main; end C10915;";
    return test::runAotModules({{"Lib10915", kLib10915}, {"App10915", app}},
                               "App10915");
}

}  // namespace

// `is` across the boundary, with the prelude type in a parameter, the return,
// a type argument and a nested function type. The last two lines are tests
// against a DIFFERENT function type and stay False.
BEZEL_TEST(xmod_fn_type_prelude_identity_10915,
           imported_function_value_is_its_own_type_spec_12_7) {
    auto r = run10915(
        "Console.WriteLine(F10915.Param() is (DayOfWeek) -> int); "
        "Console.WriteLine(F10915.Result() is () -> DayOfWeek); "
        "Console.WriteLine("
        "F10915.Inside() is (Array<DayOfWeek>, DayOfWeek?) -> int); "
        "Console.WriteLine(F10915.Nested() is ((DayOfWeek) -> int) -> int); "
        "Console.WriteLine(F10915.Param() is (DayOfWeek?) -> int); "
        "Console.WriteLine(F10915.Param() is (int) -> int);");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("True\nTrue\nTrue\nTrue\nFalse\nFalse\n"));
}

// `as` reads the same identity: the value comes back and can be called.
BEZEL_TEST(xmod_fn_type_prelude_identity_10915,
           imported_function_value_narrows_with_as_spec_12_7) {
    auto r = run10915(
        "var f := F10915.Param() as ((DayOfWeek) -> int); "
        "if f <> null then Console.WriteLine(f(DayOfWeek.Monday)); "
        "else Console.WriteLine(\"null\"); end;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

}  // namespace bezel::module
