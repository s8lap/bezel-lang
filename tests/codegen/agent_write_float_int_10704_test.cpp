// Regression tests for #10704 — an `int`/`long` argument at an
// `ISerializer`-typed call site CRASHED THE COMPILER with malformed IR.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// spec §5.1 "Implicit conversions" (v0.361) states the widening table:
//
//   | From     | Implicitly converts to                                                     |
//   | `sbyte`  | `short`, `int`, `long`, `float`, `double`, `decimal`                              |
//   | `byte`   | `short`, `ushort`, `int`, `uint`, `long`, `ulong`, `float`, `double`, `decimal`     |
//   | `short`  | `int`, `long`, `float`, `double`, `decimal`                                      |
//   | `ushort` | `int`, `uint`, `long`, `ulong`, `float`, `double`, `decimal`                        |
//   | `int`    | `long`, `float`, `double`, `decimal`                                             |
//   | `uint`   | `long`, `ulong`, `float`, `double`, `decimal`                                     |
//   | `long`   | `float`, `double`, `decimal`                                                     |
//   | `ulong`  | `float`, `double`, `decimal`                                                     |
//   | `float`  | `double`                                                                         |
//   | `char`   | `int`, `uint`, `long`, `ulong`, `float`, `double`, `decimal`                        |
//
// So an INTEGER source is ADMITTED at a `double` parameter, and §5.1
// converts VALUES: the `uint` 4000000000 is a POSITIVE number, so the
// conversion must carry 4000000000 across — a conversion that yields
// -294967296 has converted the 32-bit BIT PATTERN, not the value.
//
// stdlib §2.14 "Serialization vocabulary" (v0.361) declares the `ISerializer`
// agent surface, whose float member is
//
//   method WriteFloat(value: double);
//
// so the parameter at that member is a `double` and §5.1's table governs
// what may be passed there.
//
// WHAT THE DEFECT WAS.
//
// The agent path's write-surface lowering
// (`src/codegen/LlvmBackend_Serialization.cpp`, `lowerSerializerWriteMethod`)
// converted the argument with `CreateFPExt` whenever the value was not already
// a `double`. `CreateFPExt` is the FLOAT-extend: it operates on a
// floating-point value. Handing it an integer is INVALID LLVM whatever the
// integer's signedness, so the compiler ABORTED:
//
//   FPExt only operates on FP
//     %wrflt.v = fpext i32 %15 to double
//   bezelc: codegen error: IR verification failed (malformed IR emitted)
//
// and the program that crashed the compiler is a SPEC-LEGAL one: the ordinary
// path (a user-declared class with `WriteFloat(value: double)`) accepts the
// same argument and runs it.
//
// THE FIX.
//
// The integer-to-floating conversion is SIGNEDNESS-AWARE, exactly as it is at
// every other §5.1 numeric widening in the compiler: an unsigned source uses
// `uitofp` (which preserves the VALUE), a signed source keeps the `sitofp` it
// always had (so a negative signed operand keeps its sign and every signed
// result is bit-for-bit what it was). The instruction is selected by the house
// predicate `isUnsignedTargetExpr` (#7242), not by a signedness re-derived at
// this site. A `float` source keeps its `fpext` — the one binary-float
// widening §5.1 admits.
//
// THE MATRIX.
//
// The rows below pin BOTH directions at once: the UNSIGNED rows are the fix,
// and the SIGNED rows in the SAME matrix are the control that the signed path
// is unchanged. A row that routed every integer through `uitofp` would fail
// the signed rows (a negative `int` would come out as 4294967291) and pass the
// unsigned ones; a row that routed every integer through `sitofp` would fail
// the unsigned rows (the `uint` 4000000000 would come out as -294967296) and
// pass the signed ones. Both halves are therefore load-bearing.
//
// Every row asserts the OUTPUT: the program COMPILES, RUNS, and PRINTS the
// value §5.1's widening implies. On the base the program does not even
// compile — the compiler aborts with malformed IR — so a row that asserted
// only "it compiles" would be vacuous; these assert the printed value.
//
// The base-green admitting twins (the ordinary path's `int`/`long` widening,
// the `float`/`double` sources at the same member) are in the lane's
// `corpus-candidates/` directory, because a program that is green on both arms
// is not a gtest row (lane contract §7).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

using bezel::test::diagnosticMessageContains;

namespace {

// One §2.14 write per serializer, so each printed document holds exactly
// ONE value (a `JsonSerializer` accumulates writes into one document).
//
// `values` is a list of "<declaration>" strings, each of which declares a
// local of an integer type and initialises it; the write goes through the
// `ISerializer`-typed receiver `sN`, and the serializer's document is printed
// after the write.
std::string agentProg(const std::vector<std::string>& values) {
    std::string p = "module M; import System.Serialization; "
                    "public class Program "
                    "  public static method Main(): int ";
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::string n = std::to_string(i);
        p += "    using var j" + n + " := new JsonSerializer(); ";
        p += "    var s" + n + ": ISerializer := j" + n + "; ";
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::string n = std::to_string(i);
        p += "    var v" + n + ": " + values[i] + "; ";
        p += "    s" + n + ".WriteFloat(v" + n + "); ";
        p += "    Console.WriteLine(j" + n + ".ToString()); ";
    }
    p += "    Console.WriteLine(\"done\"); "
         "    return 0; "
         "  end Main; "
         "end Program;";
    return p;
}

// The accepting shape: the program RAN, it produced exactly this text, and
// it did not fail the compiler.
void expectValue(const std::vector<std::string>& values,
                 const std::string& expected) {
    auto r = runAot(agentProg(values));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    // The value channel: the program's stdout with ONE trailing line-ending
    // stripped (the same rule `runAotOut` applies), so the expectation is
    // platform-independent.
    std::string out = r.stdoutText;
    if (!out.empty() && out.back() == '\n') {
        out.pop_back();
        if (!out.empty() && out.back() == '\r') out.pop_back();
    }
    BEZEL_EXPECT_EQ(out, expected);
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN SHAPE — the `int` at the agent path.
// ===========================================================================

// `var s: ISerializer := j; s.WriteFloat(i);` where `i: int` is 5.
// §5.1 admits `int` at the §2.14 `WriteFloat(value: double)` parameter, and
// the value 5 must reach the `double` as 5.0. The JSON document the
// serializer produced is the observable: "5".
//
// On the base this program ABORTED THE COMPILER ("FPExt only operates on
// FP / %wrflt.v = fpext i32 %15 to double / IR verification failed"), so it
// printed nothing at all.
BEZEL_TEST(agent_write_float_int_10704, agent_write_float_int_widens_5_1) {
    expectValue({"int := 5"}, "5\ndone");
}

// The `long` spelling of the same shape — §5.1 admits `long` at `double` as
// well, and the value 7 must reach the `double` as 7.0.
BEZEL_TEST(agent_write_float_int_10704, agent_write_float_long_widens_5_1) {
    expectValue({"long := 7L"}, "7\ndone");
}

// ===========================================================================
// THE MATRIX — signed and unsigned side by side.
//
// The unsigned rows are the fix; the signed rows in the SAME matrix are the
// control that the signed path is unchanged.
// ===========================================================================

// The matrix at the agent path's `WriteFloat`. §5.1 admits `int`, `uint`,
// `long` and `ulong` at a `double` parameter, and all four must carry their
// VALUE across. The `uint` and `ulong` rows are the ones a pre-fix
// sign-extending `sitofp` destroyed.
//
// The `uint` 4000000000 (bit pattern 0xEE6B2800) read as the `int32`
// -294967296 by a sign-extending conversion, and the `ulong` 4000000000 as
// the `int64` -294967296 — so the two rows' expected values are the
// POSITIVE 4000000000, which is the number the source actually holds.
BEZEL_TEST(agent_write_float_int_10704,
           agent_write_float_int_long_uint_ulong_matrix_5_1) {
    expectValue({"int := 5", "long := 7L", "uint := 4000000000u",
                 "ulong := 4000000000UL"},
                "5\n7\n4000000000\n4000000000\ndone");
}

// A NEGATIVE signed operand keeps its sign: the signed path is untouched, so
// the `sitofp` it always had still applies. The `int` -5 must reach the
// `double` as -5.0.
//
// This is the row that fails if the fix routes every integer through
// `uitofp`: the `int` -5 would then arrive as the `uint` 4294967291.
BEZEL_TEST(agent_write_float_int_10704,
           agent_write_float_negative_int_keeps_its_sign_5_1) {
    expectValue({"int := -5"}, "-5\ndone");
}

// A NEGATIVE signed `long` likewise.
BEZEL_TEST(agent_write_float_int_10704,
           agent_write_float_negative_long_keeps_its_sign_5_1) {
    expectValue({"long := -7L"}, "-7\ndone");
}

// §5.1's table admits `byte` and `ushort` at `double` too. A `byte` 200
// (0xC8) sign-extends to -56 and a `ushort` 60000 (0xEA60) to -5536, so the
// pre-fix `sitofp` produced a NEGATIVE number for both; the conversion
// carries the VALUE, so both are positive.
//
// The `byte` and `ushort` are UNSIGNED in the house predicate
// (`isUnsignedPrim`: `byte`/`ushort`/`uint`/`ulong`/`char`), so these two
// rows also pin the unsigned arm of the predicate at the narrow widths.
BEZEL_TEST(agent_write_float_int_10704,
           agent_write_float_byte_and_ushort_widen_5_1) {
    expectValue({"byte := 200", "ushort := 60000"}, "200\n60000\ndone");
}

// §5.1's table admits `char` at `double`. A `char` holds a Unicode code
// point, which is never negative, so the conversion is the unsigned one
// (`isUnsignedPrim` treats `char` as unsigned) and the code point 65 ('A')
// reaches the `double` as 65.0.
//
// This row is also the CONTROL for the `char` SOURCE: it shares the
// `wrflt.v` conversion with every other row, so if the fix broke the `char`
// spelling the row would fail.
BEZEL_TEST(agent_write_float_int_10704, agent_write_float_char_widens_5_1) {
    expectValue({"char := 'A'"}, "65\ndone");
}

// A NON-CONSTANT integer operand — the conversion happens at run time, not
// at a constant fold. The value is computed by the program's own arithmetic,
// so the conversion must carry the COMPUTED number.
BEZEL_TEST(agent_write_float_int_10704,
           agent_write_float_non_constant_int_widens_5_1) {
    expectValue({"int := 5 + 2"}, "7\ndone");
}

// The same `int` at the CONCRETE `JsonSerializer` receiver (stdlib §2.15's
// `JsonSerializer` implements the §2.14 `ISerializer` surface, so the write
// surface is reached through the concrete class too). The same conversion
// must carry the value there.
//
// This row is the CONCRETE-CLASS twin of the first row: the two receivers
// reach the same §2.14 write surface, and a fix that corrected one and not
// the other would pass one row and fail this one.
BEZEL_TEST(agent_write_float_int_10704,
           agent_write_float_int_at_concrete_jsonserializer_5_1) {
    auto r = runAot(
        "module M; import System.Serialization; "
        "public class Program "
        "  public static method Main(): int "
        "    using var j := new JsonSerializer(); "
        "    var i: int := 5; "
        "    j.WriteFloat(i); "
        "    Console.WriteLine(j.ToString()); "
        "    Console.WriteLine(\"done\"); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    std::string out = r.stdoutText;
    if (!out.empty() && out.back() == '\n') {
        out.pop_back();
        if (!out.empty() && out.back() == '\r') out.pop_back();
    }
    BEZEL_EXPECT_EQ(out, "5\ndone");
}
