// Codegen — #10253 / §14.2 *Interface conformance*, §11.2, §14.1 (v0.361).
//
// THE DEFECT. A bound call `e.Get("x")` under `where E: IGet<string>` at a
// GENERIC RECORD `R<T>: IGet<T>` is devirtualised to the record's own member;
// the member's owner parameter `T` was not bound from the substituted receiver
// `R<string>`, so its specialisation returned the erased i32 placeholder while
// the caller expected `string`: LLVM IR verification failed.
//
// ORACLE. `runAot`; 200 iterations, exact stdout, no leak.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// MEASURED pre-fix (r30-c1): "Function return type does not match operand
// type of return inst!" — IR verification failure.
BEZEL_TEST(generic_record_iface_bound_10253, record_member_returns_substituted_type_spec_14_2) {
    JitResult r = runAot(
        "module M10253; "
        "public interface IGet<T> method Get(x: T): T; end IGet; "
        "public record R<T>(tag: T): IGet<T> "
        "  public method Get(x: T): T return x; end Get; "
        "end R; "
        "public class Prog "
        "  static method DS<E>(e: E): string where E: IGet<string> "
        "    return e.Get(\"x\"); end DS; "
        "  public static method Main() "
        "    var s: string := \"\"; "
        "    for var i in 0..<200 do "
        "      var r := new R<string>(\"!\"); "
        "      s := DS<R<string>>(r); "
        "    end for; "
        "    Console.WriteLine(s); "
        "  end Main; "
        "end Prog;");
    didNotCrash(r, 0, "x\n");
    assertNoLeak(r);
}
