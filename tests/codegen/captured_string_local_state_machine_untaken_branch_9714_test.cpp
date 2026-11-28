// Codegen - #9714 / §28.9 + §27.5 + §30.1 (v0.360).
//
// THE ISSUE. #9696 made a method-level `string` local that a lambda captures
// only in an UNTAKEN branch give its value back at every scope exit (a pending
// release registered at the declaration, converted by the first capture site).
// It declined a STATE-MACHINE frame (an `async` method, an iterator method), so
// the async twin of the #9696 repro still leaked what the sync one did: 7690 B /
// 400 allocations per 200 calls, and the iterator twin the same.
//
// WHY IT COULD BE ADMITTED. The local's pre-boxing alloca is a suspend-local
// that round-trips the frame at every `await` / `yield`: through its own field
// before the capture site and through the pre-box field the capture reserves
// (#3484) after it. The pending release reads that alloca, so the value it
// finds on a resumed path is the one the local holds. §28.9: "every heap object
// is disposed exactly once"; §27.5: a captured variable's storage lives as long
// as its declaring scope; §30.1: a local lives across a suspension.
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

// An ASYNC `Use(s0, n): Task<int>`; Main calls it 200 times with a fresh string
// and sums `.Result`. `callN` is an Int expression over `j`.
std::string asyncProgram(const std::string& useBody, const std::string& callN) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(s0: string, n: int): Task<int>\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"zz\" + j.ToString(), " + callN +
        ").Result;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// An ITERATOR `Gen(s0, n): IEnumerable<int>`; Main sums every yielded value.
std::string iteratorProgram(const std::string& genBody,
                            const std::string& callN) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Gen(s0: string, n: int): IEnumerable<int>\n" +
        genBody +
        "  end Gen;\n"
        "  public static method Main(): int\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      for var v in Gen(\"zz\" + j.ToString(), " + callN + ") do\n"
        "        total := total + v;\n"
        "      end for;\n"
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

// The issue's repro verbatim (an async method, the branch never taken): expected sum 0.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_repro_lambda_in_untaken_branch_spec_28_9) {
    expectClean(asyncProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "3"), "0\n");
}

// The branch taken on half the calls (n = 3, 5, 7, 9 in turn): the taken calls release through the cell, the others through the slot, and neither releases twice. Expected sum 546.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_mixed_taken_and_untaken_calls_spec_27_5) {
    expectClean(asyncProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "3 + (j mod 4) * 2"), "546\n");
}

// An `await` BEFORE the `if`: the local crosses a suspension before the capture site is reached. Expected sum 546.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_await_before_the_branch_spec_30_1) {
    expectClean(asyncProgram(
        "    var t := s0 + \"x\";\n"
        "    var w := await Tick();\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "3 + (j mod 4) * 2"), "546\n");
}

// An `await` in the branch, before the lambda is formed. Expected sum 546.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_await_in_branch_before_the_capture_spec_30_1) {
    expectClean(asyncProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var w := await Tick();\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "3 + (j mod 4) * 2"), "546\n");
}

// An `await` after the lambda is formed (the cell holder crosses it on the taken path, the pre-boxing slot on the others). Expected sum 546.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_await_after_the_capture_spec_30_1) {
    expectClean(asyncProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      var w := await Tick();\n"
        "      return f();\n"
        "    end if;\n"
        "    return 0;\n",
        "3 + (j mod 4) * 2"), "546\n");
}

// An `await` AFTER the `if`: the untaken path suspends with the local still owning its value and releases it only after the resume. Expected sum 546.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_await_after_the_if_spec_30_1) {
    expectClean(asyncProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      return f();\n"
        "    end if;\n"
        "    var w := await Tick();\n"
        "    return 0;\n",
        "3 + (j mod 4) * 2"), "546\n");
}

// The iterator twin of the issue's repro (the branch never taken): expected sum 0.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           iterator_repro_lambda_in_untaken_branch_spec_28_9) {
    expectClean(iteratorProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      yield return f();\n"
        "    end if;\n"
        "    yield return 0;\n",
        "3"), "0\n");
}

// The iterator twin with the branch taken on half the calls. Expected sum 546.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           iterator_mixed_taken_and_untaken_calls_spec_27_5) {
    expectClean(iteratorProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      yield return f();\n"
        "    end if;\n"
        "    yield return 0;\n",
        "3 + (j mod 4) * 2"), "546\n");
}

// A `yield return` BEFORE the `if`. Each call yields 7 first: expected sum 1946.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           iterator_yield_before_the_branch_spec_30_1) {
    expectClean(iteratorProgram(
        "    var t := s0 + \"x\";\n"
        "    yield return 7;\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      yield return f();\n"
        "    end if;\n"
        "    yield return 0;\n",
        "3 + (j mod 4) * 2"), "1946\n");
}

// A `yield return` in the branch, before the lambda is formed: expected sum 1246.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           iterator_yield_in_branch_before_the_capture_spec_30_1) {
    expectClean(iteratorProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      yield return 7;\n"
        "      var f := lambda() => t.Length;\n"
        "      yield return f();\n"
        "    end if;\n"
        "    yield return 0;\n",
        "3 + (j mod 4) * 2"), "1246\n");
}

// A `yield return` after the lambda is formed: expected sum 1246.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           iterator_yield_after_the_capture_spec_30_1) {
    expectClean(iteratorProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      yield return 7;\n"
        "      yield return f();\n"
        "    end if;\n"
        "    yield return 0;\n",
        "3 + (j mod 4) * 2"), "1246\n");
}

// A `yield return` AFTER the `if`: expected sum 1946.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           iterator_yield_after_the_if_spec_30_1) {
    expectClean(iteratorProgram(
        "    var t := s0 + \"x\";\n"
        "    if n > 5 then\n"
        "      var f := lambda() => t.Length;\n"
        "      yield return f();\n"
        "    end if;\n"
        "    yield return 7;\n"
        "    yield return 0;\n",
        "3 + (j mod 4) * 2"), "1946\n");
}

// The local is declared in a loop body of an async method, awaited before and
// inside the branch that forms the lambda: a fresh binding per pass (§27.5), each
// released once. Expected sum 1719.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_loop_body_local_with_awaits_spec_27_5) {
    expectClean(asyncProgram(
        "    var acc := 0;\n"
        "    for var k in 0 ..< 3 do\n"
        "      var t := s0 + k.ToString();\n"
        "      var w := await Tick();\n"
        "      if n + k > 5 then\n"
        "        var f := lambda() => t.Length;\n"
        "        var w2 := await Tick();\n"
        "        acc := acc + f() + w + w2;\n"
        "      end if;\n"
        "      acc := acc + w;\n"
        "    end for;\n"
        "    return acc;\n",
        "2 + (j mod 4)"), "1719\n");
}

// A reassignment after the awaited suspension and a throw caught in the same
// method: the exceptional and the normal exits each release the value once.
// Expected sum 5696.
BEZEL_TEST(captured_string_local_state_machine_untaken_branch_9714,
           async_try_catch_reassign_after_await_spec_28_9) {
    expectClean(asyncProgram(
        "    var t := s0 + \"x\";\n"
        "    var r := 0;\n"
        "    try\n"
        "      if n > 5 then\n"
        "        var f := lambda() => t.Length;\n"
        "        r := f();\n"
        "      end if;\n"
        "      var w := await Tick();\n"
        "      if n = 3 then\n"
        "        throw new Exception(\"e\" + t);\n"
        "      end if;\n"
        "      t := t + \"y\";\n"
        "      r := r + w;\n"
        "    catch\n"
        "      Exception => do r := r + 100; end,\n"
        "    end try;\n"
        "    return r;\n",
        "3 + (j mod 4) * 2"), "5696\n");
}
