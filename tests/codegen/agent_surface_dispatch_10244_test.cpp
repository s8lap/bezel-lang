// Regression tests for issue #10244 — a member call on a receiver statically
// typed as the built-in `ISerializer` / `IDeserializer` must reach the
// RECEIVER'S OWN declared member (§11.2), not the built-in format's binder.
//
// Spec §11.2 (v0.361): "A class implements an interface implicitly: by
// declaring matching public members"; stdlib §2.14 (v0.361) declare
// the two agent interfaces and name them the extension point ("custom
// `ISerializer`/`IDeserializer` formats, hand-driven §2.14 conformances").
//
// THE DEFECT. Codegen's built-in arms keyed on the receiver's STATIC TYPE
// NAME alone, so a value stored in an `ISerializer`-typed variable was
// routed to the built-in serializer binder, which then read the USER's
// object as a serializer handle.  MEASURED on the base: the issue's repro
// SEGFAULTED (exit 139) and the `IDeserializer` twin raised "System.
// SerializationException: Truncated binary input reading string length
// (§2.15)" — the user's own member never ran.
//
// THE FIX. The receiver's class vtable carries an itmap (slot 1); a class
// that implements an agent interface carries that interface's per-class
// itable in its itmap, and the call site asks the OBJECT for it: present ⇒
// the class's own §2.14 member runs; absent ⇒ the receiver is a built-in
// format handle and the built-in binder runs, unchanged.
//
// Each row loops 200x inside the program (a one-shot leak repro can hide
// under the sanitizer's noise) and asserts the output exactly — never the
// absence of a crash, which a program that failed to COMPILE would satisfy.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The run's diagnostics, as one text (the sanitizer reports live there).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The oracle: the program ran, exited 0, printed EXACTLY `out`, and the run
// carried no sanitizer report (the ASan/LSan leg the suite's forced-ASan
// sweep turns on).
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

// The §2.14 `ISerializer` surface, member for member (stdlib §2.14).
constexpr const char* kSerializerClass =
    "public class MySer: ISerializer\n"
    "  public method WriteInt(value: long) Console.WriteLine(\"int\"); end WriteInt;\n"
    "  public method WriteUInt(value: ulong) Console.WriteLine(\"uint\"); end WriteUInt;\n"
    "  public method WriteFloat(value: double) Console.WriteLine(\"float\"); end WriteFloat;\n"
    "  public method WriteDecimal(value: decimal) Console.WriteLine(\"dec\"); end WriteDecimal;\n"
    "  public method WriteBool(value: bool) Console.WriteLine(\"bool\"); end WriteBool;\n"
    "  public method WriteString(value: string) Console.WriteLine(\"str:\" + value); end WriteString;\n"
    "  public method WriteChar(value: char) Console.WriteLine(\"char\"); end WriteChar;\n"
    "  public method WriteNull() Console.WriteLine(\"null\"); end WriteNull;\n"
    "  public method BeginObject(fieldCount: int) Console.WriteLine(\"bo\"); end BeginObject;\n"
    "  public method WriteFieldName(name: string) Console.WriteLine(\"fn\"); end WriteFieldName;\n"
    "  public method EndObject() Console.WriteLine(\"eo\"); end EndObject;\n"
    "  public method BeginArray(elementCount: int) Console.WriteLine(\"ba\"); end BeginArray;\n"
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n"
    "end MySer;\n";

// The §2.14 `IDeserializer` surface, member for member (stdlib §2.14).
constexpr const char* kDeserializerClass =
    "public class MyDeser: IDeserializer\n"
    "  public method ReadInt(): long return 1; end ReadInt;\n"
    "  public method ReadUInt(): ulong return 2; end ReadUInt;\n"
    "  public method ReadFloat(): double return 3.0; end ReadFloat;\n"
    "  public method ReadDecimal(): decimal return 4m; end ReadDecimal;\n"
    "  public method ReadBool(): bool return true; end ReadBool;\n"
    "  public method ReadString(): string return \"mine\"; end ReadString;\n"
    "  public method ReadChar(): char return 'x'; end ReadChar;\n"
    "  public method TryReadNull(): bool return false; end TryReadNull;\n"
    "  public method BeginObject(): int return 7; end BeginObject;\n"
    "  public method ReadFieldName(): string return \"fn\"; end ReadFieldName;\n"
    "  public method SkipValue() Console.WriteLine(\"skip\"); end SkipValue;\n"
    "  public method EndObject() Console.WriteLine(\"eo\"); end EndObject;\n"
    "  public method BeginArray(): int return 9; end BeginArray;\n"
    "  public method HasMoreElements(): bool return false; end HasMoreElements;\n"
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n"
    "end MyDeser;\n";

}  // namespace

// The issue's literal repro: a user class that FULLY implements the built-in
// `ISerializer`, reached through an `ISerializer`-typed variable.  §11.2 — the
// call reaches `MySer.WriteString`, so the program prints `str:ab` then
// `done`.  On the base the program SEGFAULTED (exit 139).
BEZEL_TEST(agent_surface_dispatch_10244,
           user_serializer_through_interface_reaches_own_member) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kSerializerClass +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var s: ISerializer := new MySer();\n"
        "      s.WriteString(\"ab\");\n"
        "      Console.WriteLine(\"done\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("str:ab\ndone", 200));
}

// The `IDeserializer` twin (the issue's second repro): the same dispatch with
// a wrong VALUE instead of a crash — the built-in binder read the user's
// object as a binary stream.  The user's own `ReadString` must run.
BEZEL_TEST(agent_surface_dispatch_10244,
           user_deserializer_through_interface_reaches_own_member) {
    const JitResult r = runAot(
        std::string("module M; import System.Serialization;\n") +
        kDeserializerClass +
        "public class Program\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      var d: IDeserializer := new MyDeser();\n"
        "      var t := d.ReadString();\n"
        "      Console.WriteLine(t);\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("mine", 200));
}
