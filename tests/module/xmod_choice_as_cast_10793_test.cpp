// #10793 across a module boundary — §17.4 / §8.6 / §7.2 / §35.9, v0.363.
//
// THE RULE. §17.4: `x as T` produces `T?`; for a value-type target the
// boxed input is unboxed to the value type if compatible, and the result is
// `null` otherwise. §8.6: a value enters a box by being copied in and leaves
// it by being read out — an unboxing `as`. A choice is a value type, and
// §7.2 / §35.9 give its nullable form the tagged `{i8 hasValue,
// choiceStruct}` carrier.
//
// THE DEFECT. The `as` unbox arm of `Emitter::lowerTypeTest`
// (src/codegen/LlvmBackend_Layout.cpp) built the tagged carrier for a
// primitive / record / enum / value-builtin target but NOT for a choice, so
// a choice target fell through to the "other boxable value kinds" arm and
// produced the BARE choice struct — a value of a type the expression does
// not have.
//
// MEASURED on the base (r30-c1 @ 534231a4a): `x as Shape` at an imported
// member's `Object` formal SIGSEGVed bezelc (exit 139) in `patternMatches`
// — the `case` over the nullable choice unwrapped the wrong field and the
// `extractvalue` index was out of range. The importer's own `as` over the
// imported choice's box was malformed-IR on the base for the same reason.
//
// THE ROW. The choice is declared in `Lib`; `App` boxes it, reads it back
// with `as`, and hands it to an imported member that reads it back with `as`
// as well — both directions of the §8.6 box.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;

namespace {

const char kLib[] =
    "module Lib; "
    "public choice Shape Circle(radius: int), Square(side: int); end Shape; "
    "public class M "
    "  public static method Radius(x: Object): int "
    "    var s := x as Shape; "
    "    return (case s of Circle(r) => r, Square(w) => w, _ => -1); "
    "  end Radius; "
    "end M; ";

JitResult runApp(const std::string& body) {
    std::string app =
        "module App; import System; import Lib; "
        "public class Program "
        "  public static method Main(): int " + body +
        "    return 0; "
        "  end Main; "
        "end Program;";
    return runAotModules({ModuleSource{"Lib", kLib}, ModuleSource{"App", app}},
                         "App");
}

}  // namespace

// The importer reads the imported choice back out of the box it minted, and
// the imported member reads it back out of the box the importer passed.
//
// RED on the base (r30-c1 @ 534231a4a): the imported member's `case` over
// the nullable choice crashed bezelc (exit 139) — the compiler crashed, so
// `ran == false`.
BEZEL_TEST(xmod_choice_as_cast_10793,
           imported_choice_as_unbox_spec_17_4_8_6_35_9) {
    JitResult r = runApp(
        "var o: Object := Shape.Circle(3); "
        "var s := o as Shape; "
        "Console.WriteLine(s <> null); "
        "Console.WriteLine(s!); "
        "Console.WriteLine(M.Radius(o)); ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "True\nShape.Circle(radius: 3)\n3\n");
}
