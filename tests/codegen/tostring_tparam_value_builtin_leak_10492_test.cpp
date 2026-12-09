// Fix #10492 -- `ToString` over an `IFormattable`-bound type parameter
// instantiated at a VALUE BUILTIN (`Guid` / `TimeSpan` / `DateTime`) leaked the
// minted string, in both the `.` and the `?.` spellings, with and without a
// format (spec §14.1 / §14.2 rule 6 / §28.9, stdlib §2.5 / §2.6 / §2.18,
// v0.361).
//
// THE DEFECT. The type parameter's active monomorphization binds `T` to the
// builtin, and the lowering dispatches the value-builtin `ToString`
// (`bz_guid_to_string` / `bz_timespan_to_string_*` / `bz_datetime_to_string_fmt`),
// which mints a fresh rc := 1 string. The producer recognizer
// (`isPlusOneStringProducer`) read the receiver's SPELLED type -- a bare `T`
// whose builtin head name is in no family -- so every consumer took the minted
// string for a BORROW, retained it on top of the producer's +1 and stranded the
// producer's reference (§28.9: a +1 producer's reference is discharged exactly
// once). #10033 taught the PRIMITIVE arms to read the concrete type
// (`resolveTypeParamRef`); the value-builtin arms still read the spelled one.
//
// ORACLE. `runAotChecked` (generated-code ASan + LSan). Each program loops 200x
// so the leak of one string per call is visible to LeakSanitizer, and asserts
// the program ran, its exit code and its exact stdout. Each row drives all four
// recognizer arms for its type (`.`/`?.` x no-argument/format).

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Q<T>(e: T?)` is the `?.` spelling and `D<T>(e: T)` the `.` spelling, each at
// arity 0 (`dot0`/`nc0`) and with a format (`dotF`/`ncF`).
std::string prog(const std::string& typeArg, const std::string& value,
                 const std::string& fmt) {
    return
        "module M;\n"
        "public class Program\n"
        "  static method Dot0<T>(e: T): string where T: IFormattable\n"
        "    return e.ToString();\n"
        "  end Dot0;\n"
        "  static method DotF<T>(e: T): string where T: IFormattable\n"
        "    return e.ToString(" + fmt + ");\n"
        "  end DotF;\n"
        "  static method Nc0<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString() ?? \"n\";\n"
        "  end Nc0;\n"
        "  static method NcF<T>(e: T?): string where T: IFormattable\n"
        "    return e?.ToString(" + fmt + ") ?? \"n\";\n"
        "  end NcF;\n"
        "  public static method Main(): int\n"
        "    var a: string := \"\";\n"
        "    var b: string := \"\";\n"
        "    var c: string := \"\";\n"
        "    var d: string := \"\";\n"
        "    for var i in 0..<200 do\n"
        "      a := Dot0<" + typeArg + ">(" + value + ");\n"
        "      b := DotF<" + typeArg + ">(" + value + ");\n"
        "      c := Nc0<" + typeArg + ">(" + value + ");\n"
        "      d := NcF<" + typeArg + ">(" + value + ");\n"
        "    end for;\n"
        "    Console.WriteLine(a);\n"
        "    Console.WriteLine(b);\n"
        "    Console.WriteLine(c);\n"
        "    Console.WriteLine(d);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// stdlib §2.6: `Guid.ToString()` is the hyphenated "D" form, `ToString("N")`
// the 32-digit form.
BEZEL_TEST(tostring_tparam_value_builtin_leak_10492,
           guid_bound_type_parameter_discharges_the_minted_string_once) {
    const JitResult r =
        runAotChecked(prog("Guid", "Guid.Empty", "\"N\""));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "00000000-0000-0000-0000-000000000000\n"
                    "00000000000000000000000000000000\n"
                    "00000000-0000-0000-0000-000000000000\n"
                    "00000000000000000000000000000000\n");
}

// stdlib §2.5: `TimeSpan.ToString()` is the constant "c" form
// ("[-][d.]hh:mm:ss"), so five seconds renders "00:00:05"; the "c" format
// specifier selects the same form.
BEZEL_TEST(tostring_tparam_value_builtin_leak_10492,
           timespan_bound_type_parameter_discharges_the_minted_string_once) {
    const JitResult r =
        runAotChecked(prog("TimeSpan", "TimeSpan.FromSeconds(5)", "\"c\""));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "00:00:05\n00:00:05\n00:00:05\n00:00:05\n");
}

// stdlib §2.5: `DateTime.ToString()` is ISO 8601 ("yyyy-MM-ddTHH:mm:ss");
// the "yyyy-MM-dd" format selects the date part.
BEZEL_TEST(tostring_tparam_value_builtin_leak_10492,
           datetime_bound_type_parameter_discharges_the_minted_string_once) {
    const JitResult r = runAotChecked(
        prog("DateTime", "new DateTime(2020, 1, 2)", "\"yyyy-MM-dd\""));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    "2020-01-02T00:00:00\n2020-01-02\n"
                    "2020-01-02T00:00:00\n2020-01-02\n");
}
