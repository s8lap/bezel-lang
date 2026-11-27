// Codegen - #9696 / §28.9 + §27.5 (v0.360).
//
// THE ISSUE. A method-level `string` local captured by a lambda that is formed
// ONLY in a branch that is NOT taken leaked its value: 7690 B / 400 allocations
// per 200 calls of the issue's repro. The output was always right; the same
// method with the branch taken, or the lambda formed in the declaring scope,
// was clean.
//
// WHY. A captured string local gets no ordinary scope-end release (the escape
// walk reads any capture as a way out of the frame): its one reference is
// handed to the capture cell, and `lowerLambda` defers the content release to
// the declaring scope (`capturedCellContentRelease`). That release was
// registered at the CAPTURE SITE and read the cell holder - which is null when
// the site never runs - so (a) a scope exit lowered before the site never saw
// the entry, and (b) an exit after it found no cell and released nothing, while
// the value stayed in the original slot. §28.9: "every heap object is disposed
// exactly once"; §27.5: a captured variable's storage lives as long as its
// declaring scope.
//
// THE FIX. The entry is registered where the reference is minted (the local's
// declaration) as a release of the slot itself; the first capture site converts
// it to the cell release, which falls back to the original slot when the cell
// was never made.
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double release and a use-after-free all flip `r.ran`; stdout pins the values.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use(s0, n)` is the method under test; Main calls it 200 times with a fresh
// string and sums the results. `callN` is an Int expression over `j`.
std::string program(const std::string& useBody, const std::string& callN) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Apply(f: () -> int): int\n"
        "    return f();\n"
        "  end Apply;\n"
        "  public static method Use(s0: string, n: int): int\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"zz\" + j.ToString(), " + callN + ");\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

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

void expectClean(const std::string& src, const std::string& out) {
    JitResult r = runAotChecked(src);
    didNotCrash(r, 0, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro verbatim: the lambda sits in a branch that is never taken,
// so the capture cell is never made and the string `t` is never given back.
// Expected sum 0.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           repro_lambda_in_untaken_branch_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "3"), "0\n");
}

// The same method, the branch taken on every other call: the taken calls
// release through the cell, the others through the slot, and neither may
// release twice. Expected sum 545.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           lambda_branch_taken_on_half_the_calls_spec_27_5) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "(j mod 2) * 9"), "545\n");
}

// The lambda sits in the `else` arm; the `then` arm returns first, an exit
// lowered BEFORE the capture site. Expected sum 545.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           lambda_in_else_arm_after_an_early_return_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    if n < 5 then\n"
        "      return 0;\n"
        "    else\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 1;\n",
        "(j mod 2) * 9"), "545\n");
}

// An early `return` above an `if` that forms the lambda: the exit is lowered
// before the capture site, so the value must be released there too. Expected
// sum 963.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           early_return_before_the_capture_site_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    if n < 0 then\n"
        "      return 9;\n"
        "    end if;\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "(j mod 3) * 4 - 1"), "963\n");
}

// The capture is in the DECLARING scope (no branch), an early `return`
// precedes it: the first capture does not defer, and the early exit still owns
// the value. Expected sum 1445.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           early_return_before_a_same_scope_capture_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    if n < 0 then\n"
        "      return 9;\n"
        "    end if;\n"
        "    var f := lambda() => t.Length;\n"
        "    return f();\n",
        "(j mod 2) * 4 - 2"), "1445\n");
}

// The lambda is formed inside a `while` body under an untaken `if`; the
// declaring scope is outside the loop. Expected sum 1635.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           lambda_in_a_loop_body_not_reached_spec_27_5) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    var k := 0;\n"
        "    var i := 0;\n"
        "    while i < 3 do\n"
        "      if n > 5 then\n"
        "        var f := lambda() => t.Length;\n"
        "        k := k + f();\n"
        "      end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return k;\n",
        "(j mod 2) * 9"), "1635\n");
}

// The string local is declared inside the loop body, so each pass binds a
// fresh variable; the lambda is under an untaken `if` of that body. Expected
// sum 1635.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           declared_in_a_loop_body_spec_27_5) {
    expectClean(program(
        "    var k := 0;\n"
        "    for var i in 0 ..< 3 do\n"
        "      var t := s0 + \"x\";\n"
        "      if n > 5 then\n"
        "        var f := lambda() => t.Length;\n"
        "        k := k + f();\n"
        "      end if;\n"
        "    end for;\n"
        "    return k;\n",
        "(j mod 2) * 9"), "1635\n");
}

// The lambda is formed in one arm of a `case` statement that is not selected.
// Expected sum 545.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           lambda_in_a_case_arm_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    case n of\n"
        "      1 => do\n"
        "        var f := lambda() => t.Length;\n"
        "        return f();\n"
        "      end,\n"
        "      2 => do return 7; end\n"
        "    end case;\n"
        "    return 0;\n",
        "3 - (j mod 2) * 2"), "545\n");
}

// Two lambdas, one in each of two branches, neither taken: the string is
// released once, not once per capture site. Expected sum 360.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           two_lambdas_in_two_branches_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    if n > 7 then\n"
        "      var g := lambda() => t.Length + 1;\n"
        "      return g();\n"
        "    end if;\n"
        "    return 0;\n",
        "(j mod 3) * 4"), "360\n");
}

// The local is reassigned before the branch that would capture it; the value
// the slot holds at scope end is the reassigned one. Expected sum 645.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           reassigned_before_the_branch_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    t := t + \"y\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "(j mod 2) * 9"), "645\n");
}

// The capturing lambda is a call ARGUMENT inside the untaken branch. Expected
// sum 545.
BEZEL_TEST(captured_string_local_untaken_lambda_branch_9696,
           lambda_passed_to_a_call_in_an_untaken_branch_spec_28_9) {
    expectClean(program(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      return Apply(lambda() => t.Length);\n"
        "    end if;\n"
        "    return 0;\n",
        "(j mod 2) * 9"), "545\n");
}
