// Regression test for issue #9625 — a method PARAMETER that the body WRITES
// and that a lambda RETURNED FROM INSIDE A LOOP captures leaked the
// parameter's capture CELL on every call (8 B per call for a `string`
// parameter: the `{ ptr }` cell the capture holds by value).
//
// THE RULE. §27.5 (v0.360): "Captured variables are heap-allocated in a
// closure object" — the capture CELL is the shared storage a captured
// variable lives in — and §28.9 (v0.360) makes every such cell's lifetime
// the runtime's business: the cell is reclaimed exactly once, by whoever
// lets go LAST.
//
// THE DEFECT. The capture CELL's owner is chosen by three routes in
// `lowerLambda` (src/codegen/LlvmBackend_Exprs2.cpp, the captured-PARAMETER
// branch):
//
//   1. the envdtor cell-free (#694 / #4261-FORWARD) — the closure's envdtor
//      frees the cell. It needs the cell to have a SOLE holder, so it
//      DECLINES a capture site inside a LOOP: the write to the parameter sits
//      in a different basic block than the capture site, so `boxLocalSlot`
//      takes the GUARDED path (the cell is allocated on the first pass and
//      REUSED) and every iteration's closure holds the SAME cell; one
//      envdtor freeing it would free a cell the other iterations' closures
//      still read;
//   2. the scope-end free — the frame's own scope frees the cell. It
//      declines any cell an ESCAPING closure captures (the closure outlives
//      the frame);
//   3. the counted-cell protocol (#4509) — the frame holds ONE counted
//      reference to the cell and every env holds one; the LAST holder out
//      frees it. It is the route for a SHARED cell, and #9556 armed it for
//      the loop-shared case.
//
// A parameter that the body WRITES and that a lambda returned from inside a
// loop captures fell between all three: route 1 declined it (the loop),
// route 2 declined it (the closure escapes), and route 3 declined it as
// well — because the WRITE makes the cell #2706's "mutated shared capture
// cell", which suppresses the per-capture retain AND the envdtor's content
// release TOGETHER (the #2718 trade: a bounded leak instead of an
// over-release), and that suppression closed route 3's contents gate as
// well. The cell was therefore reclaimed by NOBODY.
//
// MEASURED on r30-c1 @ 4ea592799 with `scripts/agent_check.sh --probe
// --asan` (LeakSanitizer at exit, the issue's own 200-iteration repro):
//
//   "SUMMARY: AddressSanitizer: 1600 byte(s) leaked in 200 allocation(s)."
//
// the cell, allocated by the null-guarded `calloc` in the method's own frame.
// The program's OUTPUT was correct throughout (600).
//
// THE FIX. The counted-cell protocol counts the CELL, and the cell's
// CONTENTS are a separate object: freeing the cell does not touch the
// content's reference count. When the content release is SUPPRESSED the
// envdtor does not read the cell at all (it loads the content only to
// release it), so the contents are not entangled with the cell's lifetime at
// all — the contents gate may therefore open for the loop-shared cell, and
// the counted protocol reclaims the cell exactly once.
//
// ORACLE. `runAotChecked` (ASan over the generated module + LeakSanitizer);
// each row loops 200x so a leak (or an over-release) cannot hide under
// sanitizer noise, and each row asserts the program's own output.
//
// NOT PINNED HERE. The `s := s + "x"` twin of the same shape leaks the
// CONTENT as well (the frame's bind-time +1 on the written parameter has no
// drop site — a separate, pre-existing defect, filed with its own issue):
// a row whose program leaks is not a row, so the rows below write a LITERAL
// into the parameter and pin the CELL.
//
// per §27.5, §28.9, v0.360 (issue #9625)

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

// ROW 1 — the ISSUE'S OWN REPRO, verbatim.
//
// `Use` takes a `string` parameter and a loop count; the loop's body WRITES
// the parameter and the loop's second iteration RETURNS a lambda that
// captures it. The caller loops 200 times, each time minting a fresh string
// "zz0" … "zz199" and calling the returned closure.
//
// The expected output is 600: the length of the written value "abc", 200
// times.
//
// RED on the base: 1600 byte(s) leaked in 200 allocation(s) — the capture
// cell, 8 B per call (the program's output was already correct).
BEZEL_TEST(lambda_returned_from_loop_written_param_capture_cell_leak_9625,
           issue_repro_loop_body_write_capture_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    for var i in 0 ..< n do
      s := "abc";
      if i = 1 then
        return lambda() => s.Length;
      end if;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "600\n");
}

// ROW 2 — the NESTED-LOOP variant: the write sits in the OUTER loop's body
// and the capture site in the INNER loop's body, and the `return` leaves
// both.
//
// The write's store is in a different basic block than the capture site, so
// the cell is GUARDED-boxed (one cell, shared by the inner loop's
// iterations) and the envdtor cell-free declines it. Same expected output
// (600): the closure reads the same written value.
//
// RED on the base: the capture cell leaked, 8 B per call.
BEZEL_TEST(lambda_returned_from_loop_written_param_capture_cell_leak_9625,
           nested_loop_variant_capture_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    for var i in 0 ..< n do
      s := "abc";
      for var j in 0 ..< n do
        if j = 1 then
          return lambda() => s.Length;
        end if;
      end for;
    end for;
    return lambda() => 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "600\n");
}

// ROW 3 — the CAPTURE INSIDE THE LOOP, THE RETURN OUTSIDE variant: the
// closure is built inside the loop (so the capture site — and the write's
// store — sit in the loop's body) and returned after the loop.
//
// The closure still escapes the frame (so the scope-end free declines the
// cell) and the cell is still shared by the loop's iterations (so the
// envdtor cell-free declines it). Same expected output (600).
//
// RED on the base: the capture cell leaked, 8 B per call.
BEZEL_TEST(lambda_returned_from_loop_written_param_capture_cell_leak_9625,
           capture_in_loop_returned_after_the_loop_capture_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "abc";
      if i = 1 then
        f := lambda() => s.Length;
        break;
      end if;
    end for;
    return f;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "600\n");
}
