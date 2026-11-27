// Codegen — #9674 / §28.9 + §27.5 (v0.360).
//
// THE ISSUE. A closure LOCAL declared inside a loop body (or any block) and
// RETURNED from under an `if` of that block leaked its closure object on every
// path that did not take the `return`: one 64 B object per un-returned pass
// (a capturing local also leaked everything its environment held). The output
// was always right. Controls: `return f;` straight-line in the body, and
// `return f;` under an `if` with NO loop where the branch is taken, were clean.
//
// WHY. The escape walk read `return f;` as the local's ONE way out of the frame
// and gave it no scope-end release: a return TRANSFERS the slot's reference
// (`returnedClosureLocalOwnsPlusOne`). That is right when the return is reached
// on every path (a direct statement of the declaring block), but a `return`
// under a branch leaves every other path - a loop body's other passes, the
// method's fall-through - with a reference nobody gives back. §28.9: "every
// heap object is disposed exactly once"; §27.5: "each execution of its
// declaration binds a fresh variable", so each pass's `f` is its own binding.
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double release and a use-after-free (the returned closure is CALLED after
// the return in every row) all flip `r.ran`; stdout pins the values.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use(s0, n)` is the method under test; Main calls it 200 times with a fresh
// string, CALLS the closure it returns, and sums the results.
std::string program(const std::string& useBody, int callN = 3) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Use(s0: string, n: int): () -> int\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var f := Use(\"zz\" + j.ToString(), " + std::to_string(callN) + ");\n"
        "      total := total + f();\n"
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

// The issue's repro verbatim (no capture): pass 1 returns `f`, pass 0's `f` is
// released at its pass end. 200 x 5 = 1000.
BEZEL_TEST(loop_body_closure_local_returned_under_branch_9674,
           for_body_local_returned_under_if_spec_28_9) {
    expectClean(program(
        "    for var i in 0 ..< n do\n"
        "      var f := lambda() => 5;\n"
        "      if i = 1 then\n"
        "        return f;\n"
        "      end if;\n"
        "    end for;\n"
        "    return lambda() => 0;\n"), "1000\n");
}

// The CAPTURING twin (the issue's second measurement): the closure holds the
// loop variable; the returned one is called after the return (value 1 per call
// -> 200), so a release that ran too early would be a use-after-free.
BEZEL_TEST(loop_body_closure_local_returned_under_branch_9674,
           for_body_capturing_local_returned_under_if_spec_27_5) {
    expectClean(program(
        "    for var i in 0 ..< n do\n"
        "      var f := lambda() => i + s0.Length * 0;\n"
        "      if i = 1 then\n"
        "        return f;\n"
        "      end if;\n"
        "    end for;\n"
        "    return lambda() => 0;\n"), "200\n");
}

// A `while` body: the same per-pass binding (§27.5).
BEZEL_TEST(loop_body_closure_local_returned_under_branch_9674,
           while_body_local_returned_under_if_spec_27_5) {
    expectClean(program(
        "    var i := 0;\n"
        "    while i < n do\n"
        "      var f := lambda() => 5;\n"
        "      if i = 1 then\n"
        "        return f;\n"
        "      end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return lambda() => 0;\n"), "1000\n");
}

// Returns on both an `if` and a nested `if` in the body: three passes, the
// third returns (i + 5 = 7 -> 1400).
BEZEL_TEST(loop_body_closure_local_returned_under_branch_9674,
           for_body_local_returned_under_nested_if_spec_28_9) {
    expectClean(program(
        "    for var i in 0 ..< n do\n"
        "      var f := lambda() => i + 5;\n"
        "      if i > 0 then\n"
        "        if i = 2 then\n"
        "          return f;\n"
        "        end if;\n"
        "      end if;\n"
        "    end for;\n"
        "    return lambda() => 0;\n"), "1400\n");
}

// No pass takes the return: every pass's `f` is released at its pass end, and
// the method's own fallback closure is what is returned (value 0).
BEZEL_TEST(loop_body_closure_local_returned_under_branch_9674,
           for_body_local_never_returned_spec_28_9) {
    expectClean(program(
        "    for var i in 0 ..< n do\n"
        "      var f := lambda() => 5;\n"
        "      if i = 99 then\n"
        "        return f;\n"
        "      end if;\n"
        "    end for;\n"
        "    return lambda() => 0;\n"), "0\n");
}

// No loop at all: a method-level local returned under an `if` whose branch is
// NOT taken (n = 3 here is > 1, so call with n = 1 via the loop bound below).
// The fall-through path must give the local's reference back.
BEZEL_TEST(loop_body_closure_local_returned_under_branch_9674,
           method_local_returned_under_untaken_if_spec_28_9) {
    expectClean(program(
        "    var f := lambda() => 5;\n"
        "    if n > 5 then\n"
        "      return f;\n"
        "    end if;\n"
        "    return lambda() => 0;\n"), "0\n");
}

// Two closure locals in one body, each returned under its own `if`: each one's
// release is armed independently.
BEZEL_TEST(loop_body_closure_local_returned_under_branch_9674,
           two_body_locals_returned_under_separate_ifs_spec_28_9) {
    expectClean(program(
        "    for var i in 0 ..< n do\n"
        "      var f := lambda() => 5;\n"
        "      var g := lambda() => 6;\n"
        "      if i = 1 then\n"
        "        return g;\n"
        "      end if;\n"
        "      if i = 2 then\n"
        "        return f;\n"
        "      end if;\n"
        "    end for;\n"
        "    return lambda() => 0;\n"), "1200\n");
}
