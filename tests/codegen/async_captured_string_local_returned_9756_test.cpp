// Codegen - #9756 / §28.9 + §30.1 + §27.5 (v0.360).
//
// THE ISSUE. An ASYNC method's `string` local captured by a lambda declared in
// a deeper scope (a branch, a loop body) and then returned by name SEGVed: the
// owner scope's deferred captured-cell content release (#3752,
// `capturedCellContentRelease`; armed in a state-machine frame since #9714)
// gives the local's single reference back on every exit of that scope, the
// return edge included, while the task's result slot had taken that very
// reference without one of its own. `<task>.Result` on a `Task<string>` then
// read (and released) a freed string.
//
// THE FIX. The async return arm mints the result slot a reference of its own
// for such a local, before the edge's disposals and before a `finally` route
// stashes the value; a local the #9726 / #9727 mint already covers is skipped.
// §28.9: "every heap object is disposed exactly once".
//
// The two `await`-consumer CONTROLS guard the other side: `await` is the only
// consumer inside async code (§30.3), and it still treats a `Task<string>`
// result as a borrow (#5311's consumer half), so an over-broad mint shows up
// there as a leak per call.
//
// `runAotChecked` runs the program under ASan/LSan, so a use-after-free, a
// double release and a leak all flip the row; stdout pins the first call's
// result and the total length over 200 calls.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

enum class Consumer { Result, Await };

// `Use(p, n): Task<string>` is the ASYNC method under test. The program prints
// the result of `Use("abc", probeN)`, then the total result length of 200
// calls with `n = j mod 8`: read through `.Result` from Main, or through
// `await` from an async `Drive` with a named argument.
std::string program(const std::string& useBody, const std::string& probeN,
                    Consumer consumer) {
    std::string src =
        "module M;\n"
        "import System;\n"
        "public class Program\n"
        "  public static async method Tick(): Task<int>\n"
        "    return 1;\n"
        "  end Tick;\n"
        "  public static async method Use(p: string, n: int): Task<string>\n" +
        useBody +
        "  end Use;\n";
    if (consumer == Consumer::Result)
        return src +
            "  public static method Main(): int\n"
            "    Console.WriteLine(Use(\"abc\", " + probeN + ").Result);\n"
            "    var total := 0;\n"
            "    for var j in 0 ..< 200 do\n"
            "      total := total + Use(\"pp\" + j.ToString(), j mod 8)"
            ".Result.Length;\n"
            "    end for;\n"
            "    Console.WriteLine($\"{total}\");\n"
            "    return 0;\n"
            "  end Main;\n"
            "end Program;\n";
    return src +
        "  public static async method Drive(): Task<int>\n"
        "    var first := await Use(\"abc\", " + probeN + ");\n"
        "    Console.WriteLine(first);\n"
        "    var total := 0;\n"
        "    for var j in 0 ..< 200 do\n"
        "      var s := \"pp\" + j.ToString();\n"
        "      var g := await Use(s, j mod 8);\n"
        "      total := total + g.Length;\n"
        "    end for;\n"
        "    return total;\n"
        "  end Drive;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine($\"{Drive().Result}\");\n"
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
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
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

// The issue's repro: a `string` local captured by a lambda declared in a
// branch, written by it after an `await`, then returned.
BEZEL_TEST(async_captured_string_local_returned_9756,
           issue_repro_written_after_await_in_a_branch_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"w\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"none\" + t.Length.ToString();\n",
        "3", Consumer::Result),
        "abcxw\n1036\n");
}

// No `await`: the owner scope's captured-cell content release alone frees the
// returned value.
BEZEL_TEST(async_captured_string_local_returned_9756,
           written_in_a_branch_with_no_await_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"w\"; end;\n"
        "      f();\n"
        "      if n = 3 then\n"
        "        return t;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "3", Consumer::Result),
        "abcxw\n861\n");
}

// The return is unconditional at the end of the capturing branch.
BEZEL_TEST(async_captured_string_local_returned_9756,
           returned_at_the_end_of_the_branch_spec_30_1) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"w\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "      return t;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "3", Consumer::Result),
        "abcxw\n1170\n");
}

// The lambda is declared in a loop body that awaits on every pass.
BEZEL_TEST(async_captured_string_local_returned_9756,
           captured_in_a_loop_pass_spec_30_1) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    for var i in 0 ..< 2 do\n"
        "      var f := lambda() => do t := t + \"w\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "      if n = i then\n"
        "        return t;\n"
        "      end if;\n"
        "    end for;\n"
        "    return \"none\";\n",
        "1", Consumer::Result),
        "abcxww\n945\n");
}

// The return leaves through a `finally`, which stashes the value before the
// route runs.
BEZEL_TEST(async_captured_string_local_returned_9756,
           returned_through_a_finally_route_spec_27_5) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"w\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "      try\n"
        "        if n = 3 then\n"
        "          return t;\n"
        "        end if;\n"
        "      finally\n"
        "        Console.Write(\"\");\n"
        "      end try;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "3", Consumer::Result),
        "abcxw\n861\n");
}

// The lambda is declared two scopes below the local.
BEZEL_TEST(async_captured_string_local_returned_9756,
           captured_two_scopes_deep_spec_28_9) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      if n < 6 then\n"
        "        var f := lambda() => do t := t + \"w\"; end;\n"
        "        var w := await Tick();\n"
        "        f();\n"
        "        if n = 3 then\n"
        "          return t;\n"
        "        end if;\n"
        "      end if;\n"
        "    end if;\n"
        "    return \"none\";\n",
        "3", Consumer::Result),
        "abcxw\n861\n");
}

// CONTROL (green on base), through `await`, the only consumer inside async code
// (§30.3): a captured local that is NOT returned must not gain a reference.
BEZEL_TEST(async_captured_string_local_returned_9756,
           control_await_consumer_captured_local_not_returned_spec_30_3) {
    expectClean(program(
        "    var t := p + \"x\";\n"
        "    if n > 1 then\n"
        "      var f := lambda() => do t := t + \"w\"; end;\n"
        "      var w := await Tick();\n"
        "      f();\n"
        "    end if;\n"
        "    return \"none\";\n",
        "3", Consumer::Await),
        "none\n800\n");
}

// CONTROL (green on base), through `await` with a named argument: a returned
// plain `string` parameter (#9755's shape) is NOT minted by this arm, so the
// await consumer, which treats the result as a borrow (#5311), does not leak
// it.
BEZEL_TEST(async_captured_string_local_returned_9756,
           control_await_consumer_param_returned_spec_30_3) {
    expectClean(program(
        "    var w := await Tick();\n"
        "    return p;\n",
        "3", Consumer::Await),
        "abc\n890\n");
}
