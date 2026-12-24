// §14.1 / §7.4 (v0.376): a null test of a `T?` in a generic body, at T := decimal.
// The operand was compared as a `decimal`: 20 bytes were written over 16, and
// `null` was not equal to `null` (#11127).

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

BEZEL_TEST(generic_null_test_11127, null_test_of_an_optional_decimal_spec_14_1) {
    const auto r = runAotChecked(
        "module M; "
        "import System; "
        "public class C "
        "public static method P<T>(w: T?): int => (if w = null then 1 else 2); "
        "public static method Q<T>(w: T?): int => (if w is not null then 1 else 2); "
        "public static method E<T>(a: T?, b: T?): bool where T: IEquatable<T> => a = b; "
        "end C; "
        "public class G<T> "
        "private _v: T? := null; "
        "public method Set(x: T?) _v := x; end Set; "
        "public method Has(): bool => _v <> null; "
        "end G; "
        "public class Program "
        "public static method Main(): int "
        "Console.WriteLine($\"{C.P<decimal>(1.5m)} {C.P<decimal>(null)}\"); "
        "Console.WriteLine($\"{C.Q<decimal>(1.5m)} {C.Q<decimal>(null)}\"); "
        "Console.WriteLine($\"{C.E<decimal>(1.5m, 1.50m)} \" + "
        "$\"{C.E<decimal>(1.5m, null)} {C.E<decimal>(null, null)}\"); "
        "using var g := new G<decimal>(); Console.WriteLine($\"{g.Has()}\"); "
        "g.Set(0m); Console.WriteLine($\"{g.Has()}\"); "
        "return 0; "
        "end Main; "
        "end Program; ");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2 1\n1 2\nTrue False True\nFalse\nTrue\n");
}

// §8.4 / §7.2 / §14.1 (v0.376): `a = b` with `a: T?` and `b: T` was malformed IR
// at every T, and a compiler crash at decimal.
BEZEL_TEST(generic_null_test_11127, optional_against_plain_equality_spec_8_4) {
    const auto r = runAotChecked(
        "module M; "
        "import System; "
        "public class C "
        "public static method E<T>(a: T?, b: T): bool where T: IEquatable<T> => a = b; "
        "public static method N<T>(a: T, b: T?): bool where T: IEquatable<T> => a <> b; "
        "end C; "
        "public class Program "
        "public static method Main(): int "
        "Console.WriteLine($\"{C.E<decimal>(1.5m, 1.50m)} {C.E<decimal>(1.5m, 2m)} \" + "
        "$\"{C.E<decimal>(null, 0m)} {C.N<decimal>(0m, null)}\"); "
        "Console.WriteLine($\"{C.E<int>(7, 7)} {C.E<int>(7, 8)} \" + "
        "$\"{C.E<int>(null, 0)} {C.N<int>(0, null)}\"); "
        "Console.WriteLine($\"{C.E<string>(\"a\", \"a\")} {C.E<string>(\"a\", \"b\")} \" + "
        "$\"{C.E<string>(null, \"\")} {C.N<string>(\"\", null)}\"); "
        "return 0; "
        "end Main; "
        "end Program; ");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "True False False True\nTrue False False True\n"
                    "True False False True\n");
}
