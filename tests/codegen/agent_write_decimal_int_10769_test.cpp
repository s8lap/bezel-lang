// Regression tests for #10769 — an `int`/`long`/`uint`/`char` argument at an
// `ISerializer`-typed `WriteDecimal` call site was DROPPED by the built-in
// serializer binder, which then wrote an UNINITIALISED 16-byte slot.
//
// WHAT THE DOCUMENTS REQUIRE.
//
// spec §5.1 "Implicit conversions" (v0.362) states the widening table:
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
// So an INTEGER source is ADMITTED at a `decimal` parameter, and §5.1 converts
// VALUES: the `uint` 4294967295 is a POSITIVE number, so the conversion must
// carry 4294967295 across — a conversion that yields -1 has converted the
// 32-bit BIT PATTERN, not the value.
//
// stdlib §2.14 "Serialization vocabulary" (v0.362) declares the `ISerializer`
// agent surface, whose decimal member is
//
//   method WriteDecimal(value: decimal);
//
// so the parameter at that member is a `decimal` and §5.1's table governs what
// may be passed there.
//
// WHAT THE DEFECT WAS.
//
// The built-in format's write-surface lowering
// (`src/codegen/LlvmBackend_Serialization.cpp`, `lowerSerializerWriteMethod`)
// stored the argument into the 16-byte decimal slot ONLY when the value was
// already a decimal struct:
//
//   if (v->getType() == decimalStructType())
//       builder_.CreateStore(v, decSlot);
//
// so an INTEGER source — the §5.1-admitted one — left the slot
// UNINITIALISED, and the uninitialised bytes were written out.  The observable
// was a silent wrong value AND a read of uninitialised memory:
//
//   var s: ISerializer := new JsonSerializer();
//   var i: int := 7;
//   s.WriteDecimal(i);
//   Console.WriteLine(s.ToString());     // prints 2800513259477670366676632728
//
// The sibling arms (`WriteInt`, `WriteUInt`, `WriteFloat`, `WriteChar`) have
// always converted their argument to the §2.14 parameter's type; this one did
// not, so `WriteDecimal` was the ONE member of the §2.14 write surface that
// §5.1's table reached without a conversion.
//
// THE FIX.
//
// The argument is converted to the decimal struct by `agentConvertArg` — the
// helper the agent surface's own-member arm calls for the very same §2.14
// parameter — which is §5.1's ONE numeric widening (`coerceNumericToType`)
// with the integer-to-decimal step `emitIntToDecimal`.  The source's OWN
// signedness is asked through the house predicate `isUnsignedTargetExpr`
// (#7242), so an UNSIGNED source (`uint`/`ulong`/`byte`/`ushort`/`char`) keeps
// its VALUE.
//
// THE MATRIX.
//
// The rows below pin BOTH directions at once: the UNSIGNED rows are the fix,
// and the SIGNED rows in the SAME matrix are the control that the signed path
// is unchanged.  A row that routed every integer through the unsigned
// conversion would fail the signed rows (a negative `int` would come out as
// 4294967291) and pass the unsigned ones; a row that routed every integer
// through the signed conversion would fail the unsigned rows (the `uint`
// 4294967295 would come out as -1) and pass the signed ones.  Both halves are
// therefore load-bearing.
//
// Every row asserts the OUTPUT: the program COMPILES, RUNS, and PRINTS the
// value §5.1's widening implies.  On the base the program compiles and prints
// the uninitialised bytes instead — a wrong value — so a row that asserted
// only "it compiles" would be vacuous; these assert the printed value.
//
// The base-green admitting twins (the ordinary path's integer widening and the
// `decimal` source at the same member) are in the lane's `corpus-candidates/`
// directory, because a program that is green on both arms is not a gtest row
// (lane contract §7).

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

using bezel::test::diagnosticMessageContains;

namespace {

// One §2.14 write per serializer, so each printed document holds exactly ONE
// value (a `JsonSerializer` accumulates writes into one document).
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
        p += "    s" + n + ".WriteDecimal(v" + n + "); ";
        p += "    Console.WriteLine(j" + n + ".ToString()); ";
    }
    p += "    Console.WriteLine(\"done\"); "
         "    return 0; "
         "  end Main; "
         "end Program;";
    return p;
}

// The accepting shape: the program RAN, it produced exactly this text, and it
// did not fail the compiler.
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

// `var s: ISerializer := j; s.WriteDecimal(i);` where `i: int` is 7.
// §5.1 admits `int` at the §2.14 `WriteDecimal(value: decimal)` parameter, and
// the value 7 must reach the `decimal` as 7.  The JSON document the serializer
// produced is the observable: "7".
//
// On the base this program compiled and printed the UNINITIALISED bytes of the
// 16-byte slot (e.g. "2800513259477670366676632728"), so the row failed.
BEZEL_TEST(agent_write_decimal_int_10769, agent_write_decimal_int_widens_5_1) {
    expectValue({"int := 7"}, "7\ndone");
}

// The `long` spelling of the same shape — §5.1 admits `long` at `decimal` as
// well, and the value 7 must reach the `decimal` as 7.
BEZEL_TEST(agent_write_decimal_int_10769, agent_write_decimal_long_widens_5_1) {
    expectValue({"long := 7L"}, "7\ndone");
}

// ===========================================================================
// THE MATRIX — signed and unsigned side by side.
//
// The unsigned rows are the fix; the signed rows in the SAME matrix are the
// control that the signed path is unchanged.
// ===========================================================================

// The matrix at the agent path's `WriteDecimal`.  §5.1 admits `int`, `uint`,
// `long` and `ulong` at a `decimal` parameter, and all four must carry their
// VALUE across.  The `uint` and `ulong` rows are the ones a sign-extending
// conversion would destroy.
//
// The `uint` 4294967295 (bit pattern 0xFFFFFFFF) read as the `int32` -1 by a
// sign-extending conversion, and the `ulong` 18446744073709551615 as the
// `int64` -1 — so the two rows' expected values are the POSITIVE numbers the
// sources actually hold.
BEZEL_TEST(agent_write_decimal_int_10769,
           agent_write_decimal_int_long_uint_ulong_matrix_5_1) {
    expectValue({"int := 7", "long := 4294967296L", "uint := 4294967295u",
                 "ulong := 18446744073709551615UL"},
                "7\n4294967296\n4294967295\n18446744073709551615\ndone");
}

// A NEGATIVE signed operand keeps its sign: the signed path is untouched, so
// the sign-extending conversion it always had still applies.  The `int` -5
// must reach the `decimal` as -5.
//
// This is the row that fails if the fix routes every integer through the
// unsigned conversion: the `int` -5 would then arrive as 4294967291.
BEZEL_TEST(agent_write_decimal_int_10769,
           agent_write_decimal_negative_int_keeps_its_sign_5_1) {
    expectValue({"int := -5"}, "-5\ndone");
}

// A NEGATIVE signed `long` likewise.
BEZEL_TEST(agent_write_decimal_int_10769,
           agent_write_decimal_negative_long_keeps_its_sign_5_1) {
    expectValue({"long := -7L"}, "-7\ndone");
}

// §5.1's table admits `byte` and `ushort` at `decimal` too.  A `byte` 200
// (0xC8) sign-extends to -56 and a `ushort` 60000 (0xEA60) to -5536, so a
// sign-extending conversion would produce a NEGATIVE number for both; the
// conversion carries the VALUE, so both are positive.
//
// The `byte` and `ushort` are UNSIGNED in the house predicate
// (`isUnsignedPrim`: `byte`/`ushort`/`uint`/`ulong`/`char`), so these two
// rows also pin the unsigned arm of the predicate at the narrow widths.
BEZEL_TEST(agent_write_decimal_int_10769,
           agent_write_decimal_byte_and_ushort_widen_5_1) {
    expectValue({"byte := 200", "ushort := 60000"}, "200\n60000\ndone");
}

// §5.1's table admits `sbyte` and `short` at `decimal` too, and both are
// SIGNED in the house predicate — so these two rows are the signed arm at the
// narrow widths: the `sbyte` -8 must stay -8 and the `short` -300 must stay
// -300 (a zero-extending conversion would give 4294967288 and 4294966996).
BEZEL_TEST(agent_write_decimal_int_10769,
           agent_write_decimal_sbyte_and_short_widen_5_1) {
    expectValue({"sbyte := -8", "short := -300"}, "-8\n-300\ndone");
}

// §5.1's table admits `char` at `decimal`.  A `char` holds a Unicode code
// point, which is never negative, so the conversion is the unsigned one
// (`isUnsignedPrim` treats `char` as unsigned) and the code point 65 ('A')
// reaches the `decimal` as 65.
//
// This row is also the CONTROL for the `char` SOURCE: it shares the
// conversion with every other row, so if the fix broke the `char` spelling the
// row would fail.
BEZEL_TEST(agent_write_decimal_int_10769, agent_write_decimal_char_widens_5_1) {
    expectValue({"char := 'A'"}, "65\ndone");
}

// A NON-CONSTANT integer operand — the conversion happens at run time, not at
// a constant fold.  The value is computed by the program's own arithmetic, so
// the conversion must carry the COMPUTED number.
BEZEL_TEST(agent_write_decimal_int_10769,
           agent_write_decimal_non_constant_int_widens_5_1) {
    expectValue({"int := 5 + 2"}, "7\ndone");
}

// The same `int` at the CONCRETE `JsonSerializer` receiver (stdlib §2.15's
// `JsonSerializer` implements the §2.14 `ISerializer` surface, so the write
// surface is reached through the concrete class too).  The same conversion
// must carry the value there.
//
// This row is the CONCRETE-CLASS twin of the first row: the two receivers
// reach the same §2.14 write surface, and a fix that corrected one and not the
// other would pass one row and fail this one.
BEZEL_TEST(agent_write_decimal_int_10769,
           agent_write_decimal_int_at_concrete_jsonserializer_5_1) {
    auto r = runAot(
        "module M; import System.Serialization; "
        "public class Program "
        "  public static method Main(): int "
        "    using var j := new JsonSerializer(); "
        "    var i: int := 7; "
        "    j.WriteDecimal(i); "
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
    BEZEL_EXPECT_EQ(out, "7\ndone");
}
