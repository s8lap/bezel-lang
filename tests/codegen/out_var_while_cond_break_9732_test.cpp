// Codegen — issue #9732: an inline `out var` recipient introduced by a
// `while` CONDITION, captured by a lambda in the loop, and read after the loop
// was left by a `break` that follows the capture, SIGSEGV'd.
//
// THE RULE.
//   §22.4 (v0.360), *`out var` declarations*: "The variable's scope is the
//     enclosing block, from the call onward." After a `break` the recipient
//     holds the value the pass that broke out stored.
//   §27.5 (v0.360), *Capture*: the lambda captures the variable itself.
//   §28.9 (v0.360), *Runtime-managed types*: every reference to a string or a
//     function value is given back exactly once.
//
// THE DEFECT. Two capture routes, both broken by a `break`:
//   * the capture in the loop's own body MOVES the slot's reference into the
//     pass's cell (#9691); only the condition's final evaluation refills the
//     slot, and a `break` skips it, so the read after the loop found null;
//   * a capture in an INNER loop keeps the slot's reference and defers the
//     content release to the outer body's scope (#3752), which the
//     `break outer` runs: it released the value and nulled the slot.
//
// THE FIX. The `break` copies the variable's value back into the slot,
// retained, before the disposals (moved route) or around them (deferred
// route); the release at the end of the block around the loop gives it back.
//
// THE ROWS (oracle: `runAotChecked`, 200 calls each). Every row is RED on
// ce64f5520 (SIGSEGV) and GREEN with the fix. Expected values are computed by
// hand: a recipient `s{m}` has length (digits of m) + 1.
//   1. the issue's repro (string);
//   2. the function-typed spelling;
//   3. the `break` crosses a `finally`;
//   4. statements after the `break` site in the body (a nested `for`);
//   5. a labelled `break outer` from an inner `while`, both recipients captured;
//   6. row 5 with only the OUTER recipient captured (the deferred route).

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
  public static method TryLt(out x: string, j: int, n: int): bool x := $"s{n + j}"; return j < 3; end TryLt;
  public static method TryLtN(out x: () -> int, j: int, n: int): bool x := lambda() => n + j; return j < 3; end TryLtN;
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
    var j := 0;
    while TryLt(out var g, j, n) do var k := lambda() => g.Length; r := r + k(); if j = 1 then break; end if; j := j + 1; end while;
    return r + g.Length;
  end Use;
)BZL";

const char* kFnSpelling = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    while TryLtN(out var h, j, n) do var k := lambda() => h(); r := r + k(); if j = 1 then break; end if; j := j + 1; end while;
    return r + h();
  end Use;
)BZL";

const char* kBreakThroughFinally = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    var c := 0;
    while TryLt(out var g, j, n) do
      var k := lambda() => g.Length;
      try
        r := r + k();
        if j = 1 then break; end if;
      finally
        c := c + 1;
      end try;
      j := j + 1;
    end while;
    return r + g.Length + c;
  end Use;
)BZL";

const char* kStatementsAfterBreak = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    while TryLt(out var g, j, n) do var k := lambda() => g.Length; r := r + k(); if j = 1 then break; end if; for var q in 0 ..< 2 do r := r + q; end for; j := j + 1; end while;
    return r + g.Length;
  end Use;
)BZL";

const char* kLabelledBreakOuter = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    var i := 0;
    outer: while TryLt(out var g, i, n) do
      j := 0;
      while TryLt(out var h, j, n * 10) do var k := lambda() => g.Length + h.Length; r := r + k(); if i = 1 and j = 1 then break outer; end if; j := j + 1; end while;
      i := i + 1;
    end outer;
    return r + g.Length;
  end Use;
)BZL";

const char* kLabelledBreakOuterOnlyOuterCaptured = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    var j := 0;
    var i := 0;
    outer: while TryLt(out var g, i, n) do
      j := 0;
      while TryLt(out var h, j, n * 10) do var k := lambda() => g.Length + 0; r := r + k() + h.Length; if i = 1 and j = 1 then break outer; end if; j := j + 1; end while;
      i := i + 1;
    end outer;
    return r + g.Length;
  end Use;
)BZL";

}  // namespace

// Row 1: the issue's repro. Per call: L(n) + L(n+1) + L(n+1).
BEZEL_TEST(codegen_out_var_while_cond_break_9732,
           issue_repro_read_after_break_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kIssueRepro)), "2074\n");
}

// Row 2: the function-typed spelling. Per call: n + (n+1) + (n+1).
BEZEL_TEST(codegen_out_var_while_cond_break_9732,
           fn_spelling_read_after_break_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnSpelling)), "60100\n");
}

// Row 3: row 1 with the `break` inside a `try` whose `finally` counts passes.
BEZEL_TEST(codegen_out_var_while_cond_break_9732,
           break_through_finally_read_after_spec_22_4_27_5_31_2) {
    BEZEL_EXPECT_EQ(runOut(prog(kBreakThroughFinally)), "2474\n");
}

// Row 4: row 1 with a nested `for` after the `break` site.
BEZEL_TEST(codegen_out_var_while_cond_break_9732,
           statements_after_break_site_read_after_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kStatementsAfterBreak)), "2274\n");
}

// Row 5: `break outer` from the inner loop; both recipients captured there.
BEZEL_TEST(codegen_out_var_while_cond_break_9732,
           labelled_break_outer_read_after_spec_22_4_27_5_21_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kLabelledBreakOuter)), "8591\n");
}

// Row 6: row 5 with only the outer loop's recipient captured.
BEZEL_TEST(codegen_out_var_while_cond_break_9732,
           labelled_break_outer_outer_recipient_captured_spec_22_4_27_5_21_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kLabelledBreakOuterOnlyOuterCaptured)),
                    "8591\n");
}
