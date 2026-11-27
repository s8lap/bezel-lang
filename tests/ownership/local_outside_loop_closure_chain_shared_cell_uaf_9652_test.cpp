// Regression test for issue #9652 — the LOCAL twin of #9648. A method LOCAL
// declared OUTSIDE every loop of its body, WRITTEN inside a loop and captured
// by a lambda formed in the SAME loop body, was boxed into a per-iteration
// SNAPSHOT cell instead of the local's one cell. A closure kept alive past its
// iteration (through a closure CHAIN, `f := lambda() => prev() + s.Length`, or
// an `Array` of closures) then read a string the loop's next write had already
// released: a heap-use-after-free.
//
// THE RULE. §27.5 (v0.360): "Modifications to a captured variable inside the
// lambda are visible outside, and vice versa." Only a `for` variable and a
// local declared INSIDE the loop body get a fresh binding per iteration ("For
// `for` loop variables, each iteration produces a fresh binding … The same
// holds for every local declared inside a loop's body"), so a local declared
// BEFORE the loop is ONE variable: every closure reads its CURRENT value
// through one shared cell, and §28.9 forbids any of them reading a freed
// object.
//
// THE DEFECT. `boxLocalSlot` (src/codegen/LlvmBackend_Layout.cpp) chose the
// by-VALUE (fresh cell per pass) mode for any slot with a RE-INITIALISING
// store in the capture site's basic block. #9648 exempted a PARAMETER of the
// function (recognised by its prologue bind store); a local has no such
// marker, so the local kept the snapshot path.
//
// THE FIX. `lowerLambda` tells `boxLocalSlot` when the captured `var` was
// declared at or outside the OUTERMOST loop of the body (its recorded scope
// depth, `declScopeDepth_`, against `loopStack_.front().scopeDepth`), and the
// local then takes #9648's by-CELL (guarded) mode, with the loop's
// pre-capture accesses redirected onto the cell.
//
// RESIDUAL, DISCLOSED. The chain programs still LEAK on the fixed compiler
// (the written captured string's last value and the per-iteration `prev`
// capture cells, exactly as #9648's rows), so those rows run under
// `runAotCheckedLenient`: AddressSanitizer's use-after-free detection is live,
// LeakSanitizer is not. Row 4 (non-escaping) is leak-clean and runs under the
// strict `runAotChecked`.
//
// per §27.5, §28.9, v0.360 (issue #9652)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion under generated-code AddressSanitizer: the
// sanitizer leg really ran (a toolchain SKIP fails the row), the program
// exited normally with the exact expected output, and neither ASan nor the
// runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("heap-use-after-free") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// ROW 1 — the ISSUE'S OWN REPRO, verbatim.
//
// Each of the three closures adds the length of the local's CURRENT value,
// "ab2" (3), so `Use` returns a chain worth 9 and the caller sums 200 of them:
// 1800.
//
// RED on the base: heap-use-after-free in `lam$1`.
BEZEL_TEST(local_outside_loop_closure_chain_shared_cell_uaf_9652,
           issue_repro_closure_chain_reads_live_local_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := s0;
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + i.ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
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
    didNotCrash(runAotCheckedLenient(source), 0, "1800\n");
}

// ROW 2 — values of DIFFERENT lengths per pass ("ab0", "ab1000", "ab2000"),
// so the output tells ONE shared cell from per-pass snapshots: every closure
// reads the final value "ab2000" (6), 18 per call, 3600. Per-pass snapshots
// would read 3 + 6 + 6 = 15 (3000).
//
// RED on the base: heap-use-after-free in `lam$1`.
BEZEL_TEST(local_outside_loop_closure_chain_shared_cell_uaf_9652,
           chain_reads_the_one_shared_local_cell_not_a_snapshot_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  public static method Use(s0: string, n: int): () -> int
    var s := s0;
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var prev := f;
      f := lambda() => prev() + s.Length;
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
    didNotCrash(runAotCheckedLenient(source), 0, "3600\n");
}

// ROW 3 — the `int` twin: no heap object for a snapshot to outlive, so the
// base did not crash; it printed the WRONG value. The local ends the loop at 4
// (= 2 + 2) and every closure of the chain reads it: 12 per call, 2400.
//
// RED on the base: "1800" — the per-pass snapshots 2 + 3 + 4 = 9 per call,
// which §27.5's "Modifications to a captured variable … are visible" forbids.
BEZEL_TEST(local_outside_loop_closure_chain_shared_cell_uaf_9652,
           int_local_chain_sees_the_final_write_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(k0: int, n: int): () -> int
    var k := k0;
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      k := i + 2;
      var prev := f;
      f := lambda() => prev() + k;
    end for;
    return f;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j, 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    const JitResult r = runAot(source);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2400\n"));
}

// ROW 4 — a NON-escaping closure called in the same pass, after a second
// write (`s := s + "x"`) that follows the capture. §27.5: the closure reads the
// variable's CURRENT value, so each pass contributes the length of the value
// with the "x": 4 + 7 + 7 = 18 per call, 3600. Leak-clean on the fix, so the
// row runs under the strict checked oracle (LeakSanitizer on).
//
// RED on the base: "bezel: fatal: refcount over-release (string)" — the
// snapshot cell's string and the alloca's write both released the same
// reference.
BEZEL_TEST(local_outside_loop_closure_chain_shared_cell_uaf_9652,
           non_escaping_closure_reads_write_after_capture_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s0: string, n: int): int
    var s := s0;
    var t := 0;
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      var g := lambda() => s.Length;
      s := s + "x";
      t := t + g();
    end for;
    return t;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use("zz" + j.ToString(), 3);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotChecked(source), 0, "3600\n");
}

// ROW 5 — no chain: each pass's closure is ADDED to an `Array` and all three
// are called after the loop. Each reads the final value "ab2000" (6): 18 per
// call, 3600.
//
// RED on the base: heap-use-after-free in `lam$0`.
BEZEL_TEST(local_outside_loop_closure_chain_shared_cell_uaf_9652,
           closures_kept_in_array_read_live_local_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  public static method Use(s0: string, n: int): int
    var s := s0;
    using var fs := new Array<() -> int>();
    for var i in 0 ..< n do
      s := "ab" + (i * 1000).ToString();
      fs.Add(lambda() => s.Length);
    end for;
    var t := 0;
    for var g in fs do
      t := t + g();
    end for;
    return t;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      total := total + Use("zz" + j.ToString(), 3);
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "3600\n");
}

// ROW 6 — the same shape one level down: a local of a LAMBDA body, declared
// before the lambda body's own loop. The lambda body is a function of its own
// whose loop stack starts empty. Expected 3600, as in row 2.
//
// RED on the base: heap-use-after-free in `lam$2`.
BEZEL_TEST(local_outside_loop_closure_chain_shared_cell_uaf_9652,
           lambda_body_local_chain_reads_live_local_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  public static method Use(s0: string, n: int): () -> int
    var mk: (string, int) -> (() -> int) := lambda(a: string, m: int) => do
      var s := a;
      var f: () -> int := lambda() => 0;
      for var i in 0 ..< m do
        s := "ab" + (i * 1000).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
      end for;
      return f;
    end;
    return mk(s0, n);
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
    didNotCrash(runAotCheckedLenient(source), 0, "3600\n");
}
