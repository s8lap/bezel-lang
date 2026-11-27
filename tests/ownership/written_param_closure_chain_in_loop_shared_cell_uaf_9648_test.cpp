// Regression test for issue #9648 — a by-value PARAMETER that the body WRITES
// inside a loop, and that a lambda formed in the SAME loop body captures, was
// boxed into a per-iteration SNAPSHOT cell instead of the parameter's one
// cell. A closure kept alive past its iteration (through a closure CHAIN,
// `f := lambda() => prev() + s.Length`) then read a string the loop's next
// write had already released: a heap-use-after-free.
//
// THE RULE. §27.5 (v0.360): "Modifications to a captured variable inside the
// lambda are visible outside, and vice versa." A parameter is ONE variable for
// the whole call — only a `for` variable and a local declared inside the loop
// body get a fresh binding per iteration ("For `for` loop variables, each
// iteration produces a fresh binding … The same holds for every local declared
// inside a loop's body") — so every closure of the chain reads the
// parameter's CURRENT value through one shared cell, and §28.9 forbids any of
// them reading a freed object.
//
// THE DEFECT. `boxLocalSlot` (src/codegen/LlvmBackend_Layout.cpp) chose the
// by-VALUE (fresh cell per pass) mode for any slot with a RE-INITIALISING store
// in the capture site's basic block — a heuristic for a `using var` declared
// inside a `while` body. The parameter's write `s := "ab" + i.ToString()` sat
// in that block, so each pass allocated a new cell seeded from the pre-boxing
// alloca, the loop's writes kept going to the alloca, and the next pass's
// write released the string the previous pass's cell still pointed at.
//
// THE FIX. A parameter of the function being emitted (recognised by the
// prologue's store of its incoming `llvm::Argument`) captured inside a loop
// takes the by-CELL (guarded) mode, as #9004's accumulating store already did:
// one cell, the loop's pre-capture accesses redirected onto it.
//
// RESIDUAL, DISCLOSED. These programs still LEAK on the fixed compiler (the
// written captured string's last value — the #2705 / #9380 family — and the
// per-iteration `prev` capture cells, which leak identically in a chain that
// does not capture the parameter at all), so the rows run under
// `runAotCheckedLenient`: AddressSanitizer's use-after-free detection is live,
// LeakSanitizer is not. The rows pin the UAF and the §27.5 VALUE, which is
// what #9648 reports.
//
// per §27.5, §28.9, v0.360 (issue #9648)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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
// runtime's §28.9 over-release check fired. `runAotCheckedLenient` reports a
// sanitizer error or a crash as `ran == false`.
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
// Each of the three closures adds the length of the parameter's CURRENT
// value, "ab2" (3), so `Use` returns a chain worth 9 and the caller sums 200
// of them: 1800.
//
// RED on the base: heap-use-after-free in `lam$1` — the innermost closure of
// the chain reads the length of the string ("ab0") that the second pass's
// write released.
BEZEL_TEST(written_param_closure_chain_in_loop_shared_cell_uaf_9648,
           issue_repro_closure_chain_reads_live_param_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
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

// ROW 2 — the same chain with values of DIFFERENT lengths per pass ("ab0",
// "ab1000", "ab2000"), so the output tells ONE shared cell from per-pass
// snapshots: every closure reads the parameter's final value "ab2000" (6), so
// each call is worth 18 and the caller's sum is 3600. A per-pass snapshot
// would read 3 + 6 + 6 = 15 (3000).
//
// RED on the base: heap-use-after-free in `lam$1`, as in row 1.
BEZEL_TEST(written_param_closure_chain_in_loop_shared_cell_uaf_9648,
           chain_reads_the_one_shared_param_cell_not_a_snapshot_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: string, n: int): () -> int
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

// ROW 3 — the `int` twin: no heap object for the snapshot to outlive, so the
// base did not crash; it printed the WRONG value. The parameter ends the loop
// at 4 (= 2 + 2), every closure of the chain reads it, so each call is worth
// 12 and the sum is 2400.
//
// RED on the base: "1800" — the per-pass snapshots 2 + 3 + 4 = 9 per call,
// which §27.5's "Modifications to a captured variable … are visible" forbids.
BEZEL_TEST(written_param_closure_chain_in_loop_shared_cell_uaf_9648,
           int_param_chain_sees_the_final_write_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Use(s: int, n: int): () -> int
    var f: () -> int := lambda() => 0;
    for var i in 0 ..< n do
      s := i + 2;
      var prev := f;
      f := lambda() => prev() + s;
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

// ROW 4 — a LAMBDA's own parameter, written in a loop inside the lambda body
// and captured by the chain built there: the lambda body is a function of its
// own whose prologue binds the parameter, the same shape one level down.
// Expected 3600, as in row 2.
//
// RED on the base: heap-use-after-free in the innermost chain closure.
BEZEL_TEST(written_param_closure_chain_in_loop_shared_cell_uaf_9648,
           lambda_own_param_chain_reads_live_param_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
public class Program
  public static method Main(): int
    var mk: (string, int) -> (() -> int) := lambda(s: string, n: int) => do
      var f: () -> int := lambda() => 0;
      for var i in 0 ..< n do
        s := "ab" + (i * 1000).ToString();
        var prev := f;
        f := lambda() => prev() + s.Length;
      end for;
      return f;
    end;
    var total := 0;
    for var j in 0 ..< 200 do
      var f := mk("zz" + j.ToString(), 3);
      total := total + f();
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
)BZL";
    didNotCrash(runAotCheckedLenient(source), 0, "3600\n");
}

// ROW 5 — no chain at all: each pass's closure is ADDED to an `Array`, so
// all three closures outlive their iterations and are called after the loop.
// Each reads the parameter's final value "ab2000" (6): 18 per call, 3600.
//
// RED on the base: heap-use-after-free in `lam$0` — the first two closures'
// snapshot cells point at strings the later writes released.
BEZEL_TEST(written_param_closure_chain_in_loop_shared_cell_uaf_9648,
           closures_kept_in_array_read_live_param_spec_27_5) {
    const std::string source = R"BZL(
module M;
import System;
import System.Collections.Generic;
public class Program
  public static method Use(s: string, n: int): int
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
