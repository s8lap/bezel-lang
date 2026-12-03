// Regression tests for issue #10216 -- a string a hand-driven
// `IDeserializer.ReadString()` / `ReadFieldName()` call returns, bound to an
// INFERRED local and then RETURNED, leaks.
//
// stdlib §2.14 (v0.361) declares `method ReadString(): string;` and
// `method ReadFieldName(): string;` on `IDeserializer`; spec §28.9 / §28.3
// (v0.361): the returned string is owned by the caller and released exactly
// once. Fix #10193 made the read a +1 producer; the RETURN of a local bound to
// it (`var t := d.ReadString(); return t;`) still minted a second reference
// when the receiver was an `IDeserializer` and the local's type was inferred:
// `returnedStringLocalOwnsPlusOne` re-derived "is this local a string?" from
// sema's exprType of the init, which is not `string` for the built-in
// interface read. MEASURED on r30-c1: 7000 B / 400 allocations over 200
// iterations. Each row loops 200x under the checked (ASan/LSan) AOT oracle.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
    unsigned long long bytes = 0, allocs = 0;
    const bool saw =
        bezel::test::aot_detail::parseLeakSummary(text, bytes, allocs);
    BEZEL_EXPECT_EQ(saw ? allocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(saw ? bytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

std::string repeated(const std::string& line, int n) {
    std::string out;
    for (int i = 0; i < n; ++i) out += line + "\n";
    return out;
}

}  // namespace

// The issue's repro: `var t := d.ReadString(); return t;` over IDeserializer.
BEZEL_TEST(serialization_deserializer_return_local_leak_10216,
           read_string_return_local_interface_no_leak) {
    const JitResult r = runAotChecked(
        "module M; import System.Serialization;\n"
        "public class Program\n"
        "  public static method Rd(d: IDeserializer): string\n"
        "    var t := d.ReadString();\n"
        "    return t;\n"
        "  end Rd;\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      using var s := new BinarySerializer();\n"
        "      s.WriteString(\"ab\");\n"
        "      using var bytes := s.ToBytes();\n"
        "      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());\n"
        "      var a := Rd(d);\n"
        "      Console.WriteLine($\"[{a}]\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("[ab]", 200));
}

// The `ReadFieldName()` twin (stdlib §2.14).
BEZEL_TEST(serialization_deserializer_return_local_leak_10216,
           read_field_name_return_local_interface_no_leak) {
    const JitResult r = runAotChecked(
        "module M; import System.Serialization;\n"
        "public class Program\n"
        "  public static method Nm(d: IDeserializer): string\n"
        "    var n := d.ReadFieldName();\n"
        "    return n;\n"
        "  end Nm;\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      using var d := new JsonDeserializer(\"{\\\"id\\\":\\\"ab\\\"}\");\n"
        "      _ := d.BeginObject();\n"
        "      var a := Nm(d);\n"
        "      var v := d.ReadString();\n"
        "      Console.WriteLine($\"[{a}]=[{v}]\");\n"
        "      _ := d.EndObject();\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("[id]=[ab]", 200));
}

// A return-local through a nullable `string?` local, returned as `string?`.
BEZEL_TEST(serialization_deserializer_return_local_leak_10216,
           read_string_return_nullable_local_no_leak) {
    const JitResult r = runAotChecked(
        "module M; import System.Serialization;\n"
        "public class Program\n"
        "  public static method Rd(d: IDeserializer): string?\n"
        "    var t := d.ReadString();\n"
        "    return t;\n"
        "  end Rd;\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      using var s := new BinarySerializer();\n"
        "      s.WriteString(\"ab\");\n"
        "      using var bytes := s.ToBytes();\n"
        "      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());\n"
        "      var a := Rd(d);\n"
        "      var b := a ?? \"none\";\n"
        "      Console.WriteLine($\"[{b}]\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("[ab]", 200));
}
