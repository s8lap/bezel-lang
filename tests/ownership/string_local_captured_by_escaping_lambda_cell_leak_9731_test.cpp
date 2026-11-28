// Regression test for issue #9731 - a non-nullable `string` LOCAL that a
// lambda captures, where the lambda ESCAPES the local's scope (it is assigned
// to a function-typed local declared outside it, or added to a collection),
// leaked its 8 B capture cell: once per pass of a loop body, once per call of a
// method. The `int` twin was clean.
//
// THE RULE. §27.5 (v0.360): "Captured variables are heap-allocated in a
// closure object" - the capture CELL is the storage the captured variable
// lives in - and §28.9 (v0.360): every such cell is reclaimed exactly once, by
// whoever lets go LAST.
//
// THE DEFECT. The cell of a local that an ESCAPING lambda captures is refused
// the scope-end free (`cellFreeEligible_`) and neither envdtor free arms (the
// lambda is not the sole, returned one), so it relies on the counted-cell
// protocol (#4509: the frame and every env hold a counted reference, the last
// one out frees the cell). That protocol declined every capture whose CONTENT
// is runtime-managed - a `string` - except the loop-shared (#9631) and
// pattern-binding (#9706) cells, so a plain `string` local's cell was
// reclaimed by NOBODY. MEASURED on r30-c1 @ aacba70f3 (LeakSanitizer at exit,
// 200 passes): "SUMMARY: AddressSanitizer: 1600 byte(s) leaked in 200
// allocation(s)" for the issue's repro.
//
// THE FIX. The string local's cell joins the counted-cell admission: each
// envdtor releases the content BEFORE it drops its cell reference, so counting
// the cell leaves the content's accounting where it was (#9625's argument).
//
// ORACLE. `runAotChecked` (ASan + LeakSanitizer over the generated module);
// each row asserts the program's own output, which the fix does not change.
//
// per §27.5, §28.9, v0.360 (issue #9731)

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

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

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// ROW 1 - the ISSUE'S REPRO: the lambda over the loop-body `string` local is
// assigned to a function-typed local declared outside the loop. Expected 1.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_captured_by_escaping_lambda_cell_leak_9731,
           issue_repro_assigned_to_outer_function_local_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var total := 0;
    var i := 0;
    while i < 200 do
      var s := "n";
      f := lambda() => s.Length;
      i := i + 1;
    end while;
    total := total + f();
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1\n");
}

// ROW 2 - a `for` loop, TWO heap-allocated strings captured by one lambda,
// which the loop body itself calls. The content must still be read live: each
// pass adds len("n" + k) + len("mm" + k) = 2 x digits + 3 for k = 0..199, i.e.
// 10 x 5 + 90 x 7 + 100 x 9 = 1580, plus the final f() once more (9) = 1589.
//
// RED on r30-c1: two 8 B cells leaked per pass.
BEZEL_TEST(string_local_captured_by_escaping_lambda_cell_leak_9731,
           heap_string_two_captures_called_in_loop_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var total := 0;
    for var k in 0 ..< 200 do
      var s := "n" + k.ToString();
      var t := "mm" + k.ToString();
      f := lambda() => s.Length + t.Length;
      total := total + f();
    end for;
    total := total + f();
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1589\n");
}

// ROW 3 - the lambda is ADDED TO A COLLECTION instead of assigned (the
// issue's `fs.Add(...)` spelling). Expected 1.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_captured_by_escaping_lambda_cell_leak_9731,
           added_to_collection_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var fs := new Array<() -> int>();
    var i := 0;
    while i < 200 do
      var s := "n";
      fs.Add(lambda() => s.Length);
      i := i + 1;
    end while;
    Console.WriteLine($"{fs[0]() + fs[199]() - 1}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1\n");
}

// ROW 4 - the assignment sits in an inner loop that is left with `break`, in an
// outer loop: 20 x 5 = 100 captures. Expected 1.
//
// RED on r30-c1: 800 byte(s) leaked in 100 allocation(s).
BEZEL_TEST(string_local_captured_by_escaping_lambda_cell_leak_9731,
           break_after_assignment_nested_loop_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < 20 do
      var j := 0;
      while j < 10 do
        var s := "n";
        f := lambda() => s.Length;
        j := j + 1;
        if j > 4 then
          break;
        end if;
      end while;
      i := i + 1;
    end while;
    Console.WriteLine($"{f()}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1\n");
}

// ROW 5 - no loop: a method assigns the lambda to an outer function local and
// returns early on one path; called 200 times. n <= 3: len("abc" + n) + 1;
// n > 3: len("abc" + n). Summed over n = 0..199: 1094.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(string_local_captured_by_escaping_lambda_cell_leak_9731,
           no_loop_early_return_per_call_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Early(n: int): int
    var f: () -> int := lambda() => 0;
    var s := "abc" + n.ToString();
    f := lambda() => s.Length;
    if n > 3 then
      return f();
    end if;
    return f() + 1;
  end Early;
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 200 do
      total := total + Early(i);
      i := i + 1;
    end while;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1094\n");
}

// ROW 6 - an ASYNC method (a state-machine frame): the string local's lambda is
// assigned to an outer function local across an `await`, 50 calls x 4 passes.
// Each call returns len("n3") = 2; expected 100.
//
// RED on r30-c1: 1576 byte(s) leaked in 197 allocation(s).
BEZEL_TEST(string_local_captured_by_escaping_lambda_cell_leak_9731,
           async_method_loop_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static async method Work(n: int): Task<int>
    var f: () -> int := lambda() => 0;
    var i := 0;
    while i < n do
      var s := "n" + i.ToString();
      f := lambda() => s.Length;
      await Task.Delay(0);
      i := i + 1;
    end while;
    return f();
  end Work;
  public static method Main(): int
    var total := 0;
    var i := 0;
    while i < 50 do
      total := total + Work(4).Result;
      i := i + 1;
    end while;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "100\n");
}
