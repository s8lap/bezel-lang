// Codegen — issue #9763: in an ITERATOR or ASYNC body, an inline `out var`
// recipient declared outside every loop and written by a closure inside a
// loop lost the write (a value record) or was read after release (a `string`)
// once anything touched it between its declaration and the loop.
//
// THE RULE.
//   §22.4 (v0.360), *`out var` declarations*: "`out var name` declares a new
//     variable inline", one variable of the enclosing block.
//   §27.5 (v0.360), *Capture*: "Modifications to a captured variable inside
//     the lambda are visible outside, and vice versa."
//   §29.3 / §30.1 (v0.360): a local of an iterator / async body lives across
//     a `yield return` / `await`.
//
// THE DEFECT. #9737's one-cell mode makes such a recipient ONE variable
// across the loop's passes. A state-machine body takes it only when no access
// emitted before the capture needs `redirectSlotToCellHolder`, which declines
// such a body (fix-forward #9742, `inlineOutSlotTouchedOnlyByItsDeclaration`).
// That test admitted the slot's entry-block users and its declaring call
// only. A `yield return` / `await` between the declaration and the loop (its
// spill and restore of the slot), and a value record's zero-initialisation
// (emitted at the declaration, not in `entry`), sent the capture back to the
// per-pass mode: each pass seeded a fresh cell from the pre-boxing slot, so
// the closure's write of the previous pass was lost (value record) or the
// seed named the string that write had released (heap-use-after-free).
//
// THE FIX. An access emitted before the OUTERMOST loop around the capture
// was entered never runs again after the capture, so it needs no redirect.
// `lowerStmt` records the slot's users when that loop starts
// (`noteOutermostLoopStart`), and the test admits them as well. An access
// inside the loop before the capture still declines the mode.
//
// THE ROWS (oracle: `runAotChecked`, 200 instances each). Each is RED on
// r30-c1 5f2e1cd58 and GREEN with the fix. Expected values are computed
// from the rules above: L(n) = digits(n) + 1, and the sum of L(n) over
// n < 200 is 690.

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

const char* kIterHeader = R"BZL(
module M;
import System;
public record Pt(X: int, Y: int);
public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method FreshP(out x: Pt, n: int) x := new Pt(n, n + 1); end FreshP;
  public static method Gen(n: int): IEnumerable<int>
)BZL";

const char* kIterMain = R"BZL(
  end Gen;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do for var v in Gen(i) do sum := sum + v; end for; end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

std::string iterProg(const char* body) {
    return std::string(kIterHeader) + body + kIterMain;
}

const char* kAsyncHeader = R"BZL(
module M;
import System;
public record Pt(X: int, Y: int);
public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method FreshP(out x: Pt, n: int) x := new Pt(n, n + 1); end FreshP;
  public static async method Tick(): Task<int>
    return 1;
  end Tick;
  public static async method Use(n: int): Task<int>
    var r := 0;
)BZL";

const char* kAsyncMain = R"BZL(
  end Use;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Use(i).Result; end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

std::string asyncProg(const char* body) {
    return std::string(kAsyncHeader) + body + kAsyncMain;
}

// The issue's repro.
const char* kIterYieldBeforeLoop = R"BZL(
    FreshS(out var g, n);
    yield return 0;
    for var j in 0 ..< 3 do var k := lambda() => do g := g + "x"; return g.Length; end; yield return k(); end for;
    yield return g.Length;
)BZL";

const char* kAsyncAwaitBeforeLoop = R"BZL(
    FreshS(out var g, n);
    var t := await Tick();
    for var j in 0 ..< 3 do var k := lambda() => do g := g + "x"; return g.Length; end; r := r + k() + t; end for;
    return r + g.Length;
)BZL";

const char* kIterValueRecord = R"BZL(
    FreshP(out var p, n);
    for var j in 0 ..< 2 do var k := lambda() => do p := new Pt(p.X + 1, p.Y); return p.X; end; yield return k(); end for;
    yield return p.X;
)BZL";

const char* kAsyncValueRecord = R"BZL(
    FreshP(out var p, n);
    for var j in 0 ..< 2 do var k := lambda() => do p := new Pt(p.X + 1, p.Y); return p.X; end; r := r + k() + await Tick(); end for;
    return r + p.X;
)BZL";

const char* kIterReadBeforeLoop = R"BZL(
    FreshS(out var g, n);
    var m := g.Length;
    for var j in 0 ..< 3 do var k := lambda() => do g := g + "x"; return g.Length; end; yield return k(); end for;
    yield return m + g.Length;
)BZL";

const char* kIterEarlierLoopReads = R"BZL(
    FreshS(out var g, n);
    for var j in 0 ..< 2 do yield return g.Length; end for;
    for var j in 0 ..< 3 do var k := lambda() => do g := g + "x"; return g.Length; end; yield return k(); end for;
    yield return g.Length;
)BZL";

}  // namespace

// The issue's repro. Per instance: 0 + (L+1) + (L+2) + (L+3) + (L+3).
BEZEL_TEST(codegen_out_var_capture_state_machine_9763,
           iterator_yield_between_declaration_and_loop_closure_writes_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(iterProg(kIterYieldBeforeLoop)), "4560\n");
}

// Per call: (L+1+1) + (L+2+1) + (L+3+1) + (L+3).
BEZEL_TEST(codegen_out_var_capture_state_machine_9763,
           async_await_between_declaration_and_loop_closure_writes_spec_22_4_27_5_30_1) {
    BEZEL_EXPECT_EQ(runOut(asyncProg(kAsyncAwaitBeforeLoop)), "5160\n");
}

// Per instance: (n+1) + (n+2) + (n+2). The closure's first write must be
// what its second pass reads (§27.5).
BEZEL_TEST(codegen_out_var_capture_state_machine_9763,
           iterator_value_record_closure_writes_in_for_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(iterProg(kIterValueRecord)), "60700\n");
}

// Per call: (n+1+1) + (n+2+1) + (n+2).
BEZEL_TEST(codegen_out_var_capture_state_machine_9763,
           async_value_record_closure_writes_in_for_spec_22_4_27_5_30_1) {
    BEZEL_EXPECT_EQ(runOut(asyncProg(kAsyncValueRecord)), "61100\n");
}

// Per instance: (L+1) + (L+2) + (L+3) + L + (L+3).
BEZEL_TEST(codegen_out_var_capture_state_machine_9763,
           iterator_read_between_declaration_and_loop_closure_writes_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(iterProg(kIterReadBeforeLoop)), "5250\n");
}

// An earlier loop that only reads the recipient runs before the capturing
// loop. Per instance: 2L + (L+1) + (L+2) + (L+3) + (L+3).
BEZEL_TEST(codegen_out_var_capture_state_machine_9763,
           iterator_earlier_loop_reads_then_closure_writes_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(iterProg(kIterEarlierLoopReads)), "5940\n");
}
