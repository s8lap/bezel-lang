// Codegen - #9726 / §28.9 + §28.3 + §30.1 (v0.360).
//
// THE ISSUE. An ASYNC method's `string` local that the body returns BY NAME only
// under a branch leaked its value on every call that did not take the return
// (5250 B / 300 allocations per 200 calls of the issue's repro). #9712 fixed the
// sync twin and declined an async body, because the async `return` of a string
// local minted nothing: the task's result slot took the slot's own reference,
// so arming the local's scope-end release gave the result's reference away
// (heap-use-after-free, measured).
//
// THE FIX. The async return arm mints the result slot a reference of its OWN
// for such a local (the local is eligible for the ordinary scope-end release
// through #9712's second escape walk), before this edge's disposals run: the
// slot's reference is then given back exactly once on the returning path and on
// every other. §28.9: "every heap object is disposed exactly once"; §30.1 (the
// task completes with the value of `return expression;`).
//
// `runAotChecked` runs the program under ASan/LSan, so a leak (the bug), a
// double release and a use-after-free all flip `r.ran`; stdout pins the first
// call's result and the total length over 200 calls.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `Use(p, n): Task<string>` is the ASYNC method under test; Main prints the
// result of the returning call `Use("abc", probeN)`, then sums the result
// lengths of 200 calls with `n = j mod 4`.
std::string program(const std::string& useBody, const std::string& probeN) {
    return
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(p: string, n: int): Task<string>\n" +
        useBody +
        "  end Use;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Use(\"abc\", " + probeN + ").Result);\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + Use(\"pp\" + j.ToString(), j mod 4).Result.Length;\n"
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

// The issue's repro: an async method, the local returned when n = 1. Expected
// 700.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           issue_repro_async_return_under_one_branch_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "k1\n700\n");
}

// An `await` between the assignment and the branch. Expected 700.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           await_between_the_assignment_and_the_return_spec_30_1) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    var w := await Tick();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "k1\n700\n");
}

// The `await` sits inside the branch that returns. Expected 700.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           await_inside_the_returning_branch_spec_30_1) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      var w := await Tick();\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "k1\n700\n");
}

// The local is a COPY of the parameter (a borrow bound with its own
// reference). Expected 822.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           borrow_copy_of_a_parameter_returned_under_a_branch_spec_28_9) {
    expectClean(program(
        "    var s := p;\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "abc\n822\n");
}

// Two returns of the same local, each under its own branch. Expected 600.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           two_conditional_returns_of_the_same_local_spec_28_3) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    if n = 2 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "2"), "k2\n600\n");
}

// The return sits in a loop body. Expected 700.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           return_inside_a_loop_body_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    var i := 0;\n"
        "    while i < 3 do\n"
        "      if n = 1 and i = 2 then\n"
        "        return s;\n"
        "      end if;\n"
        "      i := i + 1;\n"
        "    end while;\n"
        "    return \"none\";\n",
        "1"), "k1\n700\n");
}

// The return leaves a `try` that has a `finally`. Expected 700.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           return_inside_a_try_with_a_finally_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    try\n"
        "      if n = 1 then\n"
        "        return s;\n"
        "      end if;\n"
        "    finally\n"
        "      Console.Write(\"\");\n"
        "    end try;\n"
        "    return \"none\";\n",
        "1"), "k1\n700\n");
}

// The local is reassigned (its first value given up, its second returned).
// Expected 750.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           reassigned_then_returned_under_a_branch_spec_28_9) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      s := \"q\" + s;\n"
        "      return s;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "1"), "qk1\n750\n");
}

// CONTROL (green on the base): the local is returned on every path, so the
// result slot's transfer was always balanced; the fix must not unbalance it.
// Expected 400.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           control_return_on_every_path_spec_28_3) {
    expectClean(program(
        "    var s := \"k\" + n.ToString();\n"
        "    if n = 1 then\n"
        "      return s;\n"
        "    end if;\n"
        "    return s;\n",
        "1"), "k1\n400\n");
}

// The async LAMBDA spelling: a block-bodied `async lambda`'s own local returned
// under a branch, with an `await` before the branch. Expected 700.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           async_lambda_local_returned_under_a_branch_with_await_spec_30_1) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static method Main(): int\n"
        "    var f: (int) -> Task<string> := async lambda(n: int) => do\n"
        "      var s := \"k\" + n.ToString();\n"
        "      var w := await Tick();\n"
        "      if n = 1 then\n"
        "        return s;\n"
        "      end if;\n"
        "      return \"none\";\n"
        "    end;\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + f(j mod 4).Result.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "700\n");
}

// The same async lambda with no `await`. Expected 700.
BEZEL_TEST(string_local_returned_by_name_async_9726,
           async_lambda_local_returned_under_a_branch_spec_30_1) {
    expectClean(
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var f: (int) -> Task<string> := async lambda(n: int) => do\n"
        "      var s := \"k\" + n.ToString();\n"
        "      if n = 1 then\n"
        "        return s;\n"
        "      end if;\n"
        "      return \"none\";\n"
        "    end;\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      total := total + f(j mod 4).Result.Length;\n"
        "    end for;\n"
        "    Console.WriteLine($\"{total}\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "700\n");
}
