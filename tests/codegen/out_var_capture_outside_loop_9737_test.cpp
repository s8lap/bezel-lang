// Codegen — issue #9737: an inline `out var` recipient declared OUTSIDE every
// loop and captured by a lambda formed INSIDE a loop, where the variable is
// written in that loop (by the closure, by a re-passed `out g`, by `ref g`),
// read a released value on the next pass.
//
// THE RULE.
//   §22.4 (v0.360), *`out var` declarations*: "`out var name` declares a new
//     variable inline", so the recipient is an ordinary local of the
//     enclosing block: ONE variable across the passes of a loop it is
//     declared outside of, exactly like a `var g := ...` there.
//   §27.5 (v0.360), *Capture*: "Modifications to a captured variable inside
//     the lambda are visible outside, and vice versa."
//   §28.9 (v0.360), *Runtime-managed types*: every reference to a string or a
//     function value is given back exactly once.
//
// THE DEFECT. `noteInlineOutVarSlot` (#9691) marks every inline-`out` slot
// fresh-per-execution, so a capture inside a loop the declaration is outside
// of allocated a NEW cell on every pass, seeded from the pre-boxing slot. A
// write through the previous pass's cell (the closure's assignment, a
// re-passed `out g` / `ref g` after the capture) released the value that slot
// still named, so the next pass's cell was seeded with a released value
// (SEGV on r30-c1 before #9717, heap-use-after-free after it).
//
// THE FIX. Such a capture takes the declared twin's one-cell (guarded) mode,
// and the pre-capture `out g` / `ref g` argument that hands the recipient's
// address to a callee is redirected to the cell, as the pre-capture loads and
// stores already are (#9004).
//
// THE ROWS (oracle: `runAotChecked`, 200 calls each). Rows 1-10 are RED on
// r30-c1 (ce64f5520; heap-use-after-free) and GREEN with the fix. The declared
// twin of every row (`var g: string := $"s{n}";`) prints the same value.
//   1. the issue's repro (q05): the closure WRITES the recipient in a `for`;
//   2. q08: `out g` re-passed after the capture in the loop;
//   3. q16: `ref g` after the capture in the loop;
//   4. row 1 in a `while` loop;
//   5. the function-typed recipient, re-passed after the capture;
//   6. two nested loops around the capture;
//   7. the capture under an `if` in the loop, a write in the loop body;
//   8. two lambdas, one writing, plus `ref g`;
//   9. the function-typed recipient written by the closure;
//  10. `while true` left by a `break` after the capture.
// Row 11 is a boundary control, GREEN on r30-c1: `out g` re-passed BEFORE the
// capture in each pass. It is RED (heap-use-after-free) under the plausible
// wrong fix that takes the one-cell mode without redirecting the call
// argument, which then writes the pre-boxing slot the cell no longer reads.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

const char* kHeader = R"BZL(
module M;
import System;
public class Program
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method Bump(ref x: string) x := x + "!"; end Bump;
)BZL";

const char* kMain = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Use(i); end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

std::string prog(const char* use) {
    return std::string(kHeader) + use + kMain;
}

const char* kIssueRepro = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 3 do
      var k := lambda() => do var l := g.Length; g := $"t{j}"; return l; end;
      r := r + k();
    end for;
    return r + g.Length;
  end Use;
)BZL";

const char* kRepassOutAfterCapture = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 3 do var k := lambda() => g.Length; r := r + k(); FreshS(out g, n + j); end for;
    return r + g.Length;
  end Use;
)BZL";

const char* kRefAfterCapture = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 3 do var k := lambda() => g.Length; r := r + k(); Bump(ref g); end for;
    return r + g.Length;
  end Use;
)BZL";

const char* kWhileClosureWrites = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    var j := 0;
    while j < 3 do var k := lambda() => do var l := g.Length; g := $"t{j}"; return l; end; r := r + k(); j := j + 1; end while;
    return r + g.Length;
  end Use;
)BZL";

const char* kFnRepass = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshN(out var h, n);
    for var j in 0 ..< 3 do var k := lambda() => h() + 1; r := r + k(); FreshN(out h, n + j); end for;
    return r + h();
  end Use;
)BZL";

const char* kNestedLoops = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var a in 0 ..< 2 do for var b in 0 ..< 2 do var k := lambda() => do var l := g.Length; g := $"u{a}{b}{n}"; return l; end; r := r + k(); end for; end for;
    return r + g.Length;
  end Use;
)BZL";

const char* kCondCaptureLoopWrite = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 4 do if j mod 2 = 0 then var k := lambda() => g.Length; r := r + k(); end if; g := g + "x"; end for;
    return r + g.Length;
  end Use;
)BZL";

const char* kTwoLambdas = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 3 do var k := lambda() => g.Length; var k2 := lambda() => do g := g + "y"; return 1; end; r := r + k() + k2(); Bump(ref g); end for;
    return r + g.Length;
  end Use;
)BZL";

const char* kFnClosureWrites = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshN(out var h, n);
    for var j in 0 ..< 3 do var k := lambda() => do var l := h(); h := lambda() => l + j; return l; end; r := r + k(); end for;
    return r + h();
  end Use;
)BZL";

const char* kWhileTrueBreak = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    var j := 0;
    while true do var k := lambda() => do g := g + "z"; return g.Length; end; r := r + k(); j := j + 1; if j = 3 then break; end if; end while;
    return r + g.Length;
  end Use;
)BZL";

const char* kRepassOutBeforeCapture = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 3 do FreshS(out g, n + j * 10); var k := lambda() => g.Length; r := r + k(); end for;
    return r + g.Length;
  end Use;
)BZL";

}  // namespace

// Row 1 (q05). On r30-c1: heap-use-after-free in `lam$1`.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           issue_repro_closure_writes_out_var_in_for_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kIssueRepro)), "1890\n");
}

// Row 2 (q08).
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           out_repassed_after_capture_in_for_spec_22_3_22_4_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kRepassOutAfterCapture)), "2766\n");
}

// Row 3 (q16).
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           ref_after_capture_in_for_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kRefAfterCapture)), "3960\n");
}

// Row 4.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           closure_writes_out_var_in_while_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kWhileClosureWrites)), "1890\n");
}

// Row 5.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           fn_out_var_repassed_after_capture_spec_22_3_22_4_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnRepass)), "80800\n");
}

// Row 6.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           closure_writes_out_var_in_nested_loops_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kNestedLoops)), "5050\n");
}

// Row 7.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           capture_under_if_write_in_loop_body_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kCondCaptureLoopWrite)), "3270\n");
}

// Row 8.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           two_lambdas_one_writing_and_ref_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kTwoLambdas)), "5760\n");
}

// Row 9.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           closure_writes_fn_out_var_in_for_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnClosureWrites)), "80400\n");
}

// Row 10.
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           closure_writes_out_var_while_true_break_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kWhileTrueBreak)), "4560\n");
}

// Row 11: boundary control, GREEN on r30-c1 (see the header).
BEZEL_TEST(codegen_out_var_capture_outside_loop_9737,
           control_out_repassed_before_capture_in_for_spec_22_3_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kRepassOutBeforeCapture)), "2840\n");
}
