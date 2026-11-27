// Regression test for issue #9609 — a lambda RETURNED FROM INSIDE A LOOP
// that captures the METHOD'S PARAMETER leaked the parameter's capture cell in
// a method that carries an `ensures` clause (8 B per call for a `string`
// parameter: the `{ ptr }` cell the capture holds by value).
//
// THE RULE. §27.5 (v0.360): "Captured variables are heap-allocated in a
// closure object" — the capture CELL is the shared storage a captured
// variable lives in, and §28.9 (v0.360) makes every such cell's lifetime the
// runtime's business: the cell is reclaimed exactly once, by whoever lets go
// LAST.
//
// THE DEFECT. The cell's owner is chosen by three routes in `lowerLambda`
// (src/codegen/LlvmBackend_Exprs2.cpp, the captured-PARAMETER branch):
//
//   1. the envdtor cell-free (#694 / #4261-FORWARD) — the closure's envdtor
//      frees the cell. It needs the cell to have a SOLE holder, so it
//      DECLINES a capture site inside a LOOP: a parameter's slot is written
//      in the prologue, so the cell is GUARDED-boxed — allocated on the first
//      pass and REUSED — and every iteration's closure holds the SAME cell.
//      One envdtor freeing it would free a cell the other iterations'
//      closures still read;
//   2. the scope-end free (#8998 / #9373) — the frame's own scope frees the
//      cell. It declines any cell an ESCAPING closure captures (the closure
//      outlives the frame), and `paramCellDeferredFree` declines any method
//      with an `ensures` clause;
//   3. the counted-cell protocol (#4509) — the frame holds ONE counted
//      reference to the cell and every env holds one; the LAST holder out
//      frees the cell. It is the route for a SHARED cell.
//
// A parameter captured by a lambda RETURNED from inside a loop, in a method
// with an `ensures` clause, was reclaimed by NOBODY: route 1 declined it (the
// loop), route 2 declined it (the clause — and the escape), and route 3
// declined it as well, because the frame's counted reference needs a SCOPE
// (`cellOwnerScope_`), which is recorded only for a method with no `ensures`
// clause: §22.16 evaluates the clause AFTER the body's scope-end disposals,
// so the release cannot be placed in the body's root scope.
//
// MEASURED on r30-c1 @ 8af7f548b with `scripts/agent_check.sh --probe
// --asan` (LeakSanitizer at exit, the issue's own 200-iteration repro):
//
//   "SUMMARY: AddressSanitizer: 1600 byte(s) leaked in 200 allocation(s)."
//
// the cell, allocated by the null-guarded `calloc` in the method's own frame.
// The program's OUTPUT was correct throughout (890).
//
// THE FIX. The frame's counted reference is dropped in the ENSURES EPILOGUE
// — after the §22.16 clause evaluation, which is the scope that outlives the
// clause's read of the parameter. The counted protocol is otherwise
// unchanged: every env announces itself with `bz_cell_retain` at the capture
// store and drops that reference in its envdtor, so the LAST holder out frees
// the cell: no leak and no over-release.
//
// ORACLE. `runAotChecked` (ASan over the generated module + LeakSanitizer);
// each row loops 200x so a leak (or an over-release) cannot hide under
// sanitizer noise, and each row asserts the program's own output.
//
// per §22.16, §27.5, §28.9, v0.360 (issue #9609)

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

// ROW 1 — the ISSUE'S OWN REPRO (the clause's `;` dropped: §22.16's clause
// syntax has no terminator).
//
// `Use` takes a `string` parameter and a loop count; the loop's second
// iteration RETURNS a lambda that captures the parameter. The caller loops
// 200 times, each time minting a fresh string "zz0" … "zz199" and calling
// the returned closure.
//
// The expected output is 890: the lengths of "zz0" … "zz199" — 10 × 3
// ("zz0" … "zz9"), 90 × 4 ("zz10" … "zz99") and 100 × 5 ("zz100" … "zz199")
// = 30 + 360 + 500.
//
// RED on the base: 1600 byte(s) leaked in 200 allocation(s) — the capture
// cell, 8 B per call (the program's output was already correct).
BEZEL_TEST(lambda_returned_from_loop_param_capture_cell_ensures_leak_9609,
           issue_repro_returned_lambda_capture_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    ensures (true)
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => s.Length;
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

// ROW 2 — the CLAUSE READS `result`.
//
// The capture site is still inside the loop, but the closure is stored in a
// HEAP OBJECT's field, so it outlives the frame and is called AFTER `Use`
// returned. The method's own result is an `int`, and the §22.16 clause reads
// it (`result` denotes the value being returned, in a read-only borrow
// position).
//
// This is the row that pins the ORDERING: the clause reads the result (and
// the parameter, through the capture cell) AFTER the body's scope-end
// disposals, so the frame's release must not run before the clause.
//
// The expected output is 1780: 890 from `Use` (the lengths of "zz0" … "zz199")
// and 890 from the closure called after `Use` returned.
//
// RED on the base: the capture cell leaked, 8 B per call.
BEZEL_TEST(lambda_returned_from_loop_param_capture_cell_ensures_leak_9609,
           ensures_clause_reading_result_capture_cell_is_reclaimed_spec_22_16) {
    const std::string source = R"BZL(
module M;
import System;
public class Holder
  public F: () -> int := lambda() => 0;
end Holder;
public class Program
  public static method Use(s: string, n: int, h: Holder): int
    ensures (result >= 0)
    for var i in 0 ..< n do
      if i = 1 then
        h.F := lambda() => s.Length;
        return h.F();
      end if;
    end for;
    return 0;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var s := "zz" + j.ToString();
      var h := new Holder();
      total := total + Use(s, 3, h);
      total := total + h.F();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(source), 0, "1780\n");
}

// ROW 3 — the `return` is OUTSIDE the loop.
//
// The capture site is still inside the loop (so the cell is still the
// parameter's GUARDED cell, shared by the loop's iterations), but the closure
// leaves the method after the loop. The cell's owner is still the frame plus
// the closure, so the same accounting applies.
//
// The expected output is 890.
//
// RED on the base: the capture cell leaked, 8 B per call.
BEZEL_TEST(lambda_returned_from_loop_param_capture_cell_ensures_leak_9609,
           return_outside_the_loop_capture_cell_is_reclaimed_spec_28_9) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    ensures (true)
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      if i = 1 then
        f := lambda() => s.Length;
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

// ROW 4 — the CLAUSE READS THE PARAMETER.
//
// The §22.16 clause may read the method's parameters as borrows, and that read
// happens AFTER the body's scope-end disposals — so it is the read the
// frame's release has to be ordered against. This row pins that ordering: a
// release placed in the body's root scope would free the cell before the
// clause reads it.
//
// The expected output is 890.
//
// RED on the base: the capture cell leaked, 8 B per call.
BEZEL_TEST(lambda_returned_from_loop_param_capture_cell_ensures_leak_9609,
           ensures_clause_reading_the_parameter_capture_cell_is_reclaimed_spec_22_16) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
    ensures (s.Length > 0)
    for var i in 0 ..< n do
      if i = 1 then
        return lambda() => s.Length;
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
