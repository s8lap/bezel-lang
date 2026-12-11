// fix #10572 (stdlib §5 / §27.1.1 / §27.3, v0.361): the stdlib §5 LINQ
// operator's FUNCTION-TYPED argument — the callback — is the operator's
// DECLARED formal, and the callback's WRITTEN parameter type is judged as a
// value's parameter slot under §27.1.1.
//
// THE ISSUE'S REPRO, VERBATIM. `Array<int>.Select(lambda(x: string) => x)`
// compiled with NO diagnostic and then SEGFAULTED at runtime (the closure read
// the `int` element as a `string`). The row below is that program through the
// AOT path: it is now REJECTED at compile time, with a real source location —
// never a runtime crash.
//
// THE BOUNDARY CONTROL (the second row). The issue's SHAPE in its ADMITTED
// form — the `Select` callback the formal declares — must keep working
// EXACTLY as before: the selector projects, the materialized array is released
// at each scope end, and nothing leaks over 200 iterations. This row is the
// check a conformance corpus case cannot express (an ASan/LSan leg over a
// loop), so it is a gtest row; it is RED under a plausible wrong fix — one
// that rejects EVERY §5 callback lambda rather than the ones that miss the
// formal — because then the program does not compile at all and the row's
// `ran` oracle fails.
//
// The rejected-shape rows live beside this one, in
// tests/sema/linq_lambda_param_types_10572_test.cpp; the ADMITTING TWINS
// (base-green controls) are left for the conformance corpus under
// `<scratch>/probes/corpus-candidates/`.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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

// §27.1.1's parameter bullet as a call reports it — the house sentence for a
// lambda whose WRITTEN parameter type does not agree with the target function
// type's parameter slot, with the stdlib §5 parameter name (`selector`,
// stdlib §5's `public method Select<U>(selector: (T) -> U): IEnumerable<U>;`)
// and the operator's own name.
constexpr const char* kLambdaParamNeedle =
    "the argument `selector` to call to `Select` is a lambda whose parameter 1 "
    "type annotation does not agree with the target function type's parameter "
    "slot";

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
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
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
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

}  // namespace

// ---------------------------------------------------------------------------
// THE ISSUE'S REPRO, verbatim (issue #10572's own repro block).
// Pre-fix: `bezelc` exited 0 with no diagnostic and the program SEGFAULTED
// (ASan: the closure read the `int` element as a `string`). Post-fix: a
// compile error naming the mismatched parameter type.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572_aot, issue_repro_rejected) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.Select(lambda(x: string) => x);
    for var s in b do
      Console.WriteLine(s);
    end for;
    return 0;
  end Main;
end Program;
)");
    const bezel::Diagnostic* found = nullptr;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(kLambdaParamNeedle) != std::string::npos) {
            found = &d;
            break;
        }
    BEZEL_EXPECT_TRUE(found != nullptr);
    if (!found) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// THE BOUNDARY CONTROL: the issue's shape in its ADMITTED form — the `Select`
// callback the formal declares — still projects, and the materialized array is
// released at every scope end (no leak over 200 iterations).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_lambda_param_types_10572_aot,
           admitted_select_projects_and_leaks_nothing) {
    auto r = runAotChecked(R"(module M;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      total += Step();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
  public static method Step(): int
    var a: Array<int> := [3, 1, 2];
    using var b := a.Select(lambda(x: int) => x + 1).ToArray();
    return b[0] + b[2];
  end Step;
end Program;
)");
    // 200 iterations of ([3, 1, 2] + 1) -> [4, 2, 3]; b[0] + b[2] = 7.
    didNotCrash(r, 0, "1400\n");
    assertNoLeak(r);
}
