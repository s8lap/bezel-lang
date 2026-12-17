// Regression tests for #10768 — the built-in serializer binder SIGN-EXTENDED
// an UNSIGNED argument to `WriteInt`, so the `uint` 4294967295 was written as
// -1.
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
// §5.1 converts the VALUE, not the bit pattern: the `uint` 4294967295 is a
// POSITIVE number, so a conversion that yields -1 has converted the 32-bit
// BIT PATTERN, not the value.  An unsigned source ZERO-extends and a signed
// one sign-extends.
//
// stdlib §2.14 "Serialization vocabulary" (v0.361) declares the `ISerializer`
// agent surface, whose integer members are
//
//   method WriteInt(value: long);
//   method BeginObject(fieldCount: int);
//   method BeginArray(elementCount: int);
//
// so the parameters at those members are a `long` and an `int`, and §5.1's
// table governs what may be passed there.
//
// WHAT THE DEFECT WAS.
//
// The built-in binder's write-surface lowering
// (`src/codegen/LlvmBackend_Serialization.cpp`, `lowerSerializerWriteMethod`)
// converted EVERY source with `CreateSExtOrTrunc`, which sign-extends.  So an
// unsigned source arrived at the `long` parameter as its sign-extended bit
// pattern: the `uint` 4294967295 as -1, the `byte` 200 as -56, the `ushort`
// 60000 as -5536.  MEASURED on the base (r30-c1):
//
//   uint   4294967295 → -1
//   byte        200  → -56
//   ushort     60000 → -5536
//
// The `BeginObject` / `BeginArray` counts were wrong the same way (the BINARY
// format's count is observable: the base's round trip printed -56 and -5536
// where the counts were 200 and 60000).
//
// The SAME shape at the AGENT DISPATCH arm over a user class was already
// right (`agentConvertArg` applies the compiler's own `coerceNumericToType`),
// and so was the ordinary call path (`coerceExprValueToSlot`): the built-in
// binder was the only spelling that drifted.
//
// THE FIX.
//
// The conversion is the compiler's own: `coerceNumericToType`, the ONE
// numeric widening every §5.1 conversion site uses, with the source's own
// signedness read through the house predicate `isUnsignedTargetExpr` (#7242)
// — exactly as the agent dispatch arm does at this very §2.14 surface.
//
// THE MATRIX.
//
// The rows below pin BOTH directions at once: the UNSIGNED sources are the
// fix, and the SIGNED sources in the SAME matrix are the control that the
// signed path is unchanged.  A fix that routed every source through the
// unsigned widening would fail the signed rows (the `int` -9 would come out as
// 4294967287) and pass the unsigned ones; a fix that kept the sign-extension
// would fail the unsigned rows.  Both halves are therefore load-bearing.
//
// Every row asserts the OUTPUT: the program COMPILES, RUNS, and PRINTS the
// value §5.1's widening implies.
//
// The base-green admitting twins (the `ulong` and `bool` sources §5.1 does
// NOT admit at these members, the already-correct `WriteUInt` / `WriteFloat`
// arms, the agent dispatch arm over a user class) are in the lane's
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
// `values` is a list of "<type> := <value>" strings, each of which declares a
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
        p += "    s" + n + ".WriteInt(v" + n + "); ";
        p += "    Console.WriteLine(j" + n + ".ToString()); ";
    }
    p += "    Console.WriteLine(\"done\"); "
         "    return 0; "
         "  end Main; "
         "end Program;";
    return p;
}

// The same matrix at the CONCRETE `JsonSerializer` receiver (stdlib §2.15:
// `JsonSerializer` implements the §2.14 `ISerializer` surface, so the write
// surface is reached through the concrete class too).
std::string concreteProg(const std::vector<std::string>& values) {
    std::string p = "module M; import System.Serialization; "
                    "public class Program "
                    "  public static method Main(): int ";
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::string n = std::to_string(i);
        p += "    using var j" + n + " := new JsonSerializer(); ";
    }
    for (std::size_t i = 0; i < values.size(); ++i) {
        const std::string n = std::to_string(i);
        p += "    var v" + n + ": " + values[i] + "; ";
        p += "    j" + n + ".WriteInt(v" + n + "); ";
        p += "    Console.WriteLine(j" + n + ".ToString()); ";
    }
    p += "    Console.WriteLine(\"done\"); "
         "    return 0; "
         "  end Main; "
         "end Program;";
    return p;
}

// The program whose stdout with ONE trailing line-ending stripped (the same
// rule `runAotOut` applies), so the expectation is platform-independent.
std::string printedText(const JitResult& r) {
    std::string out = r.stdoutText;
    if (!out.empty() && out.back() == '\n') {
        out.pop_back();
        if (!out.empty() && out.back() == '\r') out.pop_back();
    }
    return out;
}

// The oracle: the program RAN, it produced exactly this text, and it did not
// fail the compiler.
void expectPrinted(const std::string& program, const std::string& expected) {
    auto r = runAot(program);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_EQ(printedText(r), expected);
}

// The §5.1 matrix at `WriteInt(value: long)`: every integer source §5.1
// admits there, signed and unsigned side by side.
const std::vector<std::string>& writeIntMatrix() {
    static const std::vector<std::string> m = {
        "sbyte := -5",          // signed   -> sign-extends
        "int := -9",            // signed   -> sign-extends
        "byte := 200",          // UNSIGNED -> zero-extends (the fix)
        "ushort := 60000",      // UNSIGNED -> zero-extends (the fix)
        "uint := 4294967295U",  // UNSIGNED -> zero-extends (the fix)
        "char := 'A'",          // UNSIGNED -> zero-extends (the fix; a code
                                // point is never negative, so the value is
                                // the same either way — this row pins the
                                // `char` spelling)
    };
    return m;
}

}  // namespace

// ===========================================================================
// THE ISSUE'S OWN SHAPE — the `uint` at the agent path.
// ===========================================================================

// `var s: ISerializer := j; s.WriteInt(u);` where `u: uint` is 4294967295.
// §5.1 admits `uint` at the §2.14 `WriteInt(value: long)` parameter, and the
// value must reach the `long` as 4294967295 — the POSITIVE number the source
// holds.  The JSON document the serializer produced is the observable.
//
// On the base this program printed -1 (the sign-extended bit pattern).
BEZEL_TEST(serializer_write_surface_int_widening_10768,
           write_int_uint_at_iserializer_receiver_5_1) {
    expectPrinted(agentProg({"uint := 4294967295U"}), "4294967295\ndone");
}

// ===========================================================================
// THE MATRIX — signed and unsigned side by side.
//
// The unsigned sources are the fix; the signed sources in the SAME matrix are
// the control that the signed path is unchanged.
//
// §5.1's table admits `sbyte`, `short`, `int`, `long`, `byte`, `ushort`,
// `uint` and `char` at a `long` parameter, and all eight must carry their
// VALUE across.
BEZEL_TEST(serializer_write_surface_int_widening_10768,
           write_int_matrix_at_iserializer_receiver_5_1) {
    expectPrinted(agentProg(writeIntMatrix()),
                  "-5\n-9\n200\n60000\n4294967295\n65\ndone");
}

// The same matrix at the CONCRETE `JsonSerializer` receiver.  The two
// receivers reach the same §2.14 write surface, and a fix that corrected one
// and not the other would pass the row above and fail this one.
//
// On the base this program printed -56 / -5536 / -1 for the unsigned
// sources.
BEZEL_TEST(serializer_write_surface_int_widening_10768,
           write_int_matrix_at_concrete_jsonserializer_5_1) {
    expectPrinted(concreteProg(writeIntMatrix()),
                  "-5\n-9\n200\n60000\n4294967295\n65\ndone");
}

// The value comes from an EXPRESSION rather than a literal, so the widening
// is not a constant-folding artefact: the conversion must carry the computed
// number.
BEZEL_TEST(serializer_write_surface_int_widening_10768,
           write_int_non_constant_uint_widens_5_1) {
    expectPrinted(agentProg({"uint := 4294967295U - 1U"}),
                  "4294967294\ndone");
}

// ===========================================================================
// THE SAME DEFECT AT THE TWO COUNT MEMBERS.
//
// `BeginObject(fieldCount: int)` and `BeginArray(elementCount: int)` are
// §2.14's other integer parameters, and the base converted them with the
// same sign-extending `CreateSExtOrTrunc`, so a `byte`/`ushort` count
// arrived negative.
//
// The JSON format IGNORES the count (stdlib §2.15: "the `fieldCount`
// argument to `BeginObject` is advisory … and is ignored by
// `JsonSerializer`"), so the BINARY format is the observable one: it prefixes
// the count, and `BinaryDeserializer.BeginObject()` / `.BeginArray()` read it
// back.
BEZEL_TEST(serializer_write_surface_int_widening_10768,
           begin_object_and_begin_array_counts_at_binary_format_5_1) {
    const std::string p =
        "module M; import System.Serialization; "
        "public class Program "
        "  public static method Main(): int ";
    // "<member>" / "<type>" / "<value>" / "<reader>" — the reader is the
    // count the BINARY format prefixes.
    const char* kRows[][4] = {
        {"BeginObject", "byte", "200", "BeginObject"},
        {"BeginObject", "ushort", "60000", "BeginObject"},
        {"BeginObject", "sbyte", "-5", "BeginObject"},
        {"BeginArray", "byte", "200", "BeginArray"},
        {"BeginArray", "ushort", "60000", "BeginArray"},
        {"BeginArray", "sbyte", "-5", "BeginArray"},
    };
    std::string prog = p;
    for (std::size_t i = 0; i < sizeof(kRows) / sizeof(kRows[0]); ++i) {
        const std::string n = std::to_string(i);
        prog += "    using var b" + n + " := new BinarySerializer(); ";
        prog += "    var s" + n + ": ISerializer := b" + n + "; ";
        prog += "    var v" + n + ": " + kRows[i][1] + " := " + kRows[i][2] + "; ";
        prog += "    s" + n + "." + kRows[i][0] + "(v" + n + "); ";
        prog += "    s" + n + ".End" + std::string(kRows[i][0]).substr(5) + "(); ";
        prog += "    using var d" + n + " := new BinaryDeserializer(b" + n +
                ".ToBytes().AsReadOnlySpan()); ";
        prog += "    Console.WriteLine(d" + n + "." + kRows[i][3] + "()); ";
    }
    prog += "    Console.WriteLine(\"done\"); "
            "    return 0; "
            "  end Main; "
            "end Program;";
    expectPrinted(prog,
                  "200\n60000\n-5\n200\n60000\n-5\ndone");
}
