// Regression tests for issue #10228 -- a string a hand-driven
// `IDeserializer.ReadString()` call returns, bound to an INFERRED local that is
// then WRITTEN (reassigned, or written by a lambda) before it is RETURNED,
// leaks.
//
// stdlib §2.14 (v0.361) declares `method ReadString(): string;` on
// `IDeserializer`; spec §28.7 (v0.361): a store that displaces an owned value
// releases the displaced one; spec §28.9 / §28.3 (v0.361): the returned
// string is owned by the caller and released exactly once.
//
// The defect's ROOT CAUSE was not a codegen gap in the reassignment path: the
// built-in `IDeserializer` INTERFACE carried no member surface in sema, so
// `d.ReadString()` was UNTYPED and an UNTYPED initializer infers NOTHING for
// the local it binds (§21.1) -- the local had NO type, and the local-binding /
// reassignment path therefore never treated it as an owned string local (no
// §28.7 displacement release, and the return minted a second reference).
// Fix #10229 (commit 9cfed4899, `src/sema/ExprTypecheck_Calls.cpp`) gave the
// interface §2.14's read surface, so the inferred local IS `string` and the
// ordinary typed path discharges it. MEASURED: with that one sema file
// reverted to its pre-#10229 state, the two rows below leak 7000 byte(s) in
// 400 allocation(s) each over 200 iterations; on the current base they are
// clean.
//
// These two rows are the suite's §7 BOUNDARY CONTROLS: the leak oracle
// (LeakSanitizer's summary, over 200 in-program iterations) is a check a
// conformance-corpus case cannot express, so the rows live in gtest and not in
// `corpus-candidates/`. Each is red under a plausible wrong fix -- any fix
// that narrows the built-in interface's §2.14 read surface back to nothing
// (the pre-#10229 sema state), or one that types `ReadString()` as anything
// other than `string`.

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

// The issue's literal repro: `var t := d.ReadString(); t := d.ReadString();
// return t;` over an `IDeserializer` receiver. The first read is DISPLACED by
// the second (§28.7 releases it) and the second read is RETURNED with exactly
// one +1 (§28.9).
BEZEL_TEST(serialization_deserializer_written_local_leak_10228,
           read_string_reassigned_local_no_leak) {
    const JitResult r = runAotChecked(
        "module M; import System.Serialization;\n"
        "public class Program\n"
        "  public static method Rd(d: IDeserializer): string\n"
        "    var t := d.ReadString();\n"
        "    t := d.ReadString();\n"
        "    return t;\n"
        "  end Rd;\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      using var s := new BinarySerializer();\n"
        "      s.WriteString(\"ab\");\n"
        "      s.WriteString(\"cd\");\n"
        "      s.WriteInt(7);\n"
        "      using var bytes := s.ToBytes();\n"
        "      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());\n"
        "      Console.WriteLine($\"[{Rd(d)}]\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("[cd]", 200));
}

// The second shape of the issue: a local WRITTEN BY A LAMBDA and then returned
// (`var t := d.ReadString(); var f := lambda() => do t := "zz"; end; f(); return
// t;`). The lambda's write displaces the read's value (§28.7) and the returned
// value carries exactly one +1 (§28.9).
BEZEL_TEST(serialization_deserializer_written_local_leak_10228,
           read_string_lambda_written_local_no_leak) {
    const JitResult r = runAotChecked(
        "module M; import System.Serialization;\n"
        "public class Program\n"
        "  public static method Rd(d: IDeserializer): string\n"
        "    var t := d.ReadString();\n"
        "    var f := lambda() => do t := \"zz\"; end;\n"
        "    f();\n"
        "    return t;\n"
        "  end Rd;\n"
        "  public static method Main(): int\n"
        "    for var i in 0..<200 do\n"
        "      using var s := new BinarySerializer();\n"
        "      s.WriteString(\"ab\");\n"
        "      s.WriteString(\"cd\");\n"
        "      s.WriteInt(7);\n"
        "      using var bytes := s.ToBytes();\n"
        "      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());\n"
        "      Console.WriteLine($\"[{Rd(d)}]\");\n"
        "    end for;\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectClean(r, repeated("[zz]", 200));
}
