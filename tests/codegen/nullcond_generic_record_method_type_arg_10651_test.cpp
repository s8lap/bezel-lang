// Codegen — #10651 / §14.1, §7.5, §26.5, §9.2 (v0.361).
//
// THE DEFECT. A null-conditional call at a generic RECORD receiver whose
// METHOD's own type argument is spelled with the CALLER's type parameter
// fails IR verification:
//
//     static method D<T>(e: R<int>?, u: T): T?
//       return e?.Pick<T>(u);
//
// MEASURED pre-fix (r30-c1 @ a58e4fadea): "Function return type does not
// match operand type of return inst!  ret { i8, i32 } %11 … bezelc: codegen
// error: IR verification failed (malformed IR emitted)". The `.` spelling and
// the CLASS receiver of the SAME call compile and run.
//
// MECHANISM (MEASURED from the source). `lowerNullCondCall`
// (src/codegen/LlvmBackend_Calls2.cpp) installs the VALUE TYPE's own type
// parameters with `installNcValueSubst()`, which REPLACES `genericSubst_` /
// `genericSubstSemaTy_` with the value type's own parameter map — dropping
// the CALLER's map. The method's own type argument (`Pick<T>`) is written in
// the CALLER's scope, so it must be resolved against the CALLER's map; the
// bound-receiver arm (`ncBoundRecv`) passes the saved caller maps to
// `applyMethodGenericSubst` for exactly this, and the `.` spelling
// (`lowerCallDispatch`) passes them too — the VALUE-receiver arm did not.
// The caller's `T` therefore stayed unbound and the method's own `U` fell
// back to the erased i32 placeholder: the result was typed at i32 where the
// caller's `T` said a pointer, and the enclosing `return` returned the
// `{i8, i32}` nullable-value carrier where the function's `T?` says a
// pointer.
//
// ORACLE. `runAot` (the strict AOT path — fork-isolated Driver::compileFile +
// clang link + native exec; never the deprecated in-process JIT harness). 200
// iterations, exact stdout, exact exit code, and the ASan / LeakSanitizer
// legs (`assertNoLeak`).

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

// The program ran to completion: it compiled, it exited with the program's own
// exit code, it printed EXACTLY the expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's literal repro: a `?.` call at a generic RECORD receiver whose
// METHOD's own type argument is the CALLER's type parameter.
//
// MEASURED pre-fix (r30-c1 @ a58e4fadea): "codegen error: IR verification
// failed (malformed IR emitted)" — the program never ran.
BEZEL_TEST(nullcond_generic_record_method_type_arg_10651,
           nullcond_call_with_caller_type_argument_spec_14_1) {
    JitResult r = runAot(
        "module M; "
        "public record R<V>(tag: V) "
        "  public method Pick<U>(u: U): U return u; end Pick; "
        "end R; "
        "public class Prog "
        "  static method D<T>(e: R<int>?, u: T): T? "
        "    return e?.Pick<T>(u); end D; "
        "  public static method Main() "
        "    for var i in 0..<200 do "
        "      if i = 199 then "
        "        Console.WriteLine(D<string>(new R<int>(1), \"s\") ?? \"N\"); "
        "      end if; "
        "    end for; "
        "  end Main; "
        "end Prog;");
    expectClean(r, 0, "s\n");
}
