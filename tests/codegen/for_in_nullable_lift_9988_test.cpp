// fix #9988 — a `for` loop variable annotated with a NULLABLE type over a
// source whose ELEMENT is itself nullable did not lift the element's payload
// into the annotated type: `for var x: double? in Array<int?>` left the slot
// holding the source's tagged `{i8 hasValue; i32}` struct, so the body read
// an i32 payload where sema says `double?` and the compiler emitted malformed
// IR ("PHI node operands are not the same type as the result! %25 = phi i32
// [ %nv.val, %rt.body ], [ 1.500000e+00, %coal.rhs ]").
//
// spec §21.4 (v0.361): "An optional type annotation must match or be
// implicitly convertible from the source's element type." spec §5.1
// *Nullable conversions* (v0.361): "`S?` implicitly converts to `T?` whenever
// `S` implicitly converts to `T` — a present value converts by the underlying
// conversion, `null` converts to `null`", and §5.1's table gives `int` ->
// `double` (the int-to-floating widening).
//
// The ORACLE is the RUN with exact stdout (AOT harness, LeakSanitizer).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

JitResult run(const std::string& body) {
    return runAotChecked(std::string("module P9988;\nimport System;\n"
        "import System.Collections;\npublic class Program\n"
        "  public static method Main(): int\n") + body +
        "    return 0;\n  end Main;\nend Program;\n");
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// #9988: `for var x: double? in Array<int?>` — the annotated type is
// `double?`, the source element is `int?`. §5.1's nullable lifting converts
// the present `1` by the underlying `int` -> `double` conversion and keeps
// `null` as `null`, so the loop prints the converted 1 and then the `??`
// default 1.5 for the null element.
BEZEL_TEST(for_in_nullable_lift_9988, nullable_int_source_to_nullable_double) {
    expectClean(run(R"BZL(
    var ni := new Array<int?>(); ni.Add(1); ni.Add(null);
    for var x: double? in ni do Console.WriteLine(x ?? 1.5); end for;
)BZL"), 0, "1\n1.5\n");
}

// The same lift over an UNSIGNED nullable element: §5.1's int-to-floating row
// reads an unsigned source as unsigned (uitofp), so 4000000000u converts to
// 4e+09 and NOT to the -2.94967296e+08 a signed read (sitofp) of the same
// 32-bit payload would produce.
BEZEL_TEST(for_in_nullable_lift_9988, unsigned_nullable_source_zero_extends) {
    expectClean(run(R"BZL(
    var nu := new Array<uint?>(); nu.Add(4000000000u); nu.Add(null);
    for var x: double? in nu do Console.WriteLine(x ?? 1.5); end for;
)BZL"), 0, "4e+09\n1.5\n");
}

// The lift over 200 iterations of the loop, under the sanitizer: the converted
// value is a plain payload (no allocation), so nothing leaks.
BEZEL_TEST(for_in_nullable_lift_9988, repeated_loop_leaks_nothing) {
    expectClean(run(R"BZL(
    var ni := new Array<int?>(); ni.Add(1); ni.Add(null);
    var total := 0.0;
    for var k in 0..<200 do
      for var x: double? in ni do total := total + (x ?? 0.5); end for;
    end for;
    Console.WriteLine(total);
)BZL"), 0, "300\n");
}
