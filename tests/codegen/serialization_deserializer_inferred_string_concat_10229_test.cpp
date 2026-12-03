// Regression tests for issue #10229 — `t + "x"` on an INFERRED local bound to a
// built-in `IDeserializer.ReadString()` result is refused as non-string.
//
// stdlib §2.14 (v0.361) declares `method ReadString(): string;` and
// `method ReadFieldName(): string;` on `IDeserializer`; spec §4.6 (v0.361):
// "`s + t` concatenates two strings. The compiler does not implicitly convert
// other types to `string`".
//
// The defect was a MISSING SEMA TYPE, not the `+` rule: the built-in
// `IDeserializer` INTERFACE carries no member surface in sema (it has no
// `TypeDecl`), so `d.ReadString()` was left UNTYPED, and an UNTYPED
// initializer infers NOTHING for the local it binds (§21.1) — so the local
// had no type and §4.6's rule refused the concatenation with "`+` requires
// both operands to be `string`". The CONCRETE deserializers
// (`BinaryDeserializer` / `JsonDeserializer`) were already typed (fix #1397);
// only the interface they implement was not.
//
// Each row loops 200x inside the program, under the checked (ASan/LSan) AOT
// oracle, and asserts the concatenated output exactly.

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

// The issue's literal repro: `var t := d.ReadString(); t := t + "x";` over an
// `IDeserializer` receiver. §4.6 admits it — `t` is inferred `string` — and
// the program prints `abx`.
BEZEL_TEST(serialization_deserializer_inferred_string_concat_10229,
           read_string_inferred_local_concatenates) {
    const JitResult r = runAotChecked(
        "module M; import System.Serialization;\n"
        "public class Program\n"
        "  public static method Rd(d: IDeserializer): string\n"
        "    var t := d.ReadString();\n"
        "    t := t + \"x\";\n"
        "    return t;\n"
        "  end Rd;\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      using var s := new BinarySerializer();\n"
        "      s.WriteString(\"ab\");\n"
        "      using var bytes := s.ToBytes();\n"
        "      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());\n"
        "      Console.WriteLine(Rd(d));\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("abx", 200));
}

// The `ReadFieldName()` twin (stdlib §2.14) — the interface's other
// string-returning read, concatenated the same way.
BEZEL_TEST(serialization_deserializer_inferred_string_concat_10229,
           read_field_name_inferred_local_concatenates) {
    const JitResult r = runAotChecked(
        "module M; import System.Serialization;\n"
        "public class Program\n"
        "  public static method Nm(d: IDeserializer): string\n"
        "    var n := d.ReadFieldName();\n"
        "    n := n + \"x\";\n"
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
    expectClean(r, repeated("[idx]=[ab]", 200));
}
