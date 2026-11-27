// Regression test for issue #9631 — a method LOCAL declared before a loop
// and captured by a lambda formed INSIDE the loop (and returned, or kept past
// the loop) leaked its capture cell on every call: 8 B per call for a
// `string` local, 4 B for an `int` one. The LOCAL twin of #9556, whose fix
// opened only the captured-PARAMETER branch of `lowerLambda`.
//
// THE RULE. §27.5 (v0.360): "Captured variables are heap-allocated in a
// closure object" — the capture CELL is the storage the captured variable
// lives in — and §28.9 (v0.360): every such cell is reclaimed exactly once,
// by whoever lets go LAST.
//
// THE DEFECT. A local declared before the loop is boxed GUARDED: one cell,
// allocated on the first pass and reused by every iteration's closure. The
// #694 / #4261-FORWARD envdtor cell-free declines a guarded capture inside a
// loop (no single envdtor may free a cell other iterations' closures read),
// the scope-end free declines an ESCAPING capture, and the counted-cell
// protocol's locals arm (#4509) declined too: "a sole escaping capture is
// the envdtor route's business" (whose premise is false here — that route
// declined), and, for a `string` local, "the contents are managed". The cell
// was reclaimed by NOBODY. MEASURED on r30-c1 @ 1c8de405f (LeakSanitizer at
// exit, 200 calls): "SUMMARY: AddressSanitizer: 1600 byte(s) leaked in 200
// allocation(s)" for the issue's repro, 800 B / 200 for the `int` twin; the
// program's output correct throughout.
//
// THE FIX. As #9556: a loop-shared cell is a SHARED cell, and the
// counted-cell protocol (the frame and every env hold a counted reference;
// the last one out frees the cell) is the route for it. The frame's
// reference is dropped in the scope that declared the local (here the root
// scope, which every exit drains — the `return` inside the loop included).
//
// ORACLE. `runAotChecked` (ASan + LeakSanitizer over the generated module);
// each row loops 200x in-program and asserts the program's own output, which
// the fix does not change.
//
// per §27.5, §28.9, v0.360 (issue #9631)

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

// ROW 1 — the ISSUE'S OWN REPRO, verbatim. The loop's second pass RETURNS a
// lambda over the local `t := s`. Expected 890: the lengths of "zz0" …
// "zz199" = 10 x 3 + 90 x 4 + 100 x 5.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s) (the 8 B cell).
BEZEL_TEST(local_captured_in_loop_returned_lambda_cell_leak_9631,
           issue_repro_returned_lambda_local_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    var t := s;
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => t.Length;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "890\n");
}

// ROW 2 — the issue's `int` twin: the CONTENTS are not what blocked the
// reclaim. Expected 200 x (7 + 1) = 1600.
//
// RED on r30-c1: 800 byte(s) leaked in 200 allocation(s) (the 4 B cell).
BEZEL_TEST(local_captured_in_loop_returned_lambda_cell_leak_9631,
           int_local_twin_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    var t := 7;
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => t + 1;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1600\n");
}

// ROW 3 — the closure is formed in the loop, the loop is left with `break`,
// and the closure is returned AFTER the loop. Same value as ROW 1 (890).
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(local_captured_in_loop_returned_lambda_cell_leak_9631,
           break_then_return_after_loop_local_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    var t := s;
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      if i = 1 then
        f := lambda() => t.Length;
        break;
      end if;
    end for;
    return f;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "890\n");
}

// ROW 4 — a `while` loop instead of a `for` (no for-variable at all).
// Expected 890, as ROW 1.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(local_captured_in_loop_returned_lambda_cell_leak_9631,
           while_loop_returned_lambda_local_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    var t := s;
    var i := 0;
    while i < n do
      if i = 1 then
        return lambda() => t.Length;
      end if;
      i := i + 1;
    end while;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "890\n");
}

// ROW 5 — the capture site sits two loops deep; the local is declared
// outside both. The closure reads t.Length + k + i with k = 1, i = 1:
// 890 + 200 x 2 = 1290.
//
// RED on r30-c1: 1600 byte(s) leaked in 200 allocation(s).
BEZEL_TEST(local_captured_in_loop_returned_lambda_cell_leak_9631,
           nested_loops_returned_lambda_local_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    var t := s;
    for var k in 0 ..< 2 do
      for var i in 0 ..< n do
        if k = 1 and i = 1 then
          return lambda() => t.Length + k + i;
        end if;
      end for;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var f := Use(s, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1290\n");
}

// ROW 6 — an `int` local captured TOGETHER with the for-variable `i` (whose
// per-iteration cell has its own reclaim). k = 2j, i = 1: the sum over
// j < 200 of 2j + 1 = 39800 + 200 = 40000.
//
// RED on r30-c1: 800 byte(s) leaked in 200 allocation(s) (the local's cell).
BEZEL_TEST(local_captured_in_loop_returned_lambda_cell_leak_9631,
           int_local_with_for_var_co_capture_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(n: int): () -> int
    var k := n * 2;
    for var i in 0 ..< 3 do
      if i = 1 then
        return lambda() => k + i;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "40000\n");
}
