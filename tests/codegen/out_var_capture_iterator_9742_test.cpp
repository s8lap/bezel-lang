// Codegen — issue #9742: an inline `out var` recipient captured by a lambda in
// an ITERATOR method (a state-machine body) and read after a `yield return`
// SIGSEGV'd in MoveNext.
//
// THE RULE.
//   §22.4 (v0.360), *`out var` declarations*: "`out var name` declares a new
//     variable inline", an ordinary local of the enclosing block.
//   §27.5 (v0.360), *Capture*: the lambda captures the variable itself.
//   §29.3 (v0.360), iterators: a local of the body lives across a
//     `yield return`, so a later activation of MoveNext sees it.
//
// THE DEFECT. The recipient's frame field (`collectOutVarSuspendLocals`) was
// wired only by `registerOutVarStringRelease`, which declines a captured
// recipient, so the slot, and after the capture its cell holder, lived in ONE
// activation of MoveNext: the activation after the `yield` read a null holder.
// The declared twin (`var g: string := $"s{n}";`) is a LocalDecl, frame-backed
// by `collectSuspendLocals`, and prints the expected value.
//
// THE FIX. A captured inline `out var` recipient of a state-machine body
// whose slot fits a pointer is wired to its reserved frame field when its slot
// is made; lowerLambda then moves the field onto the cell holder (#1377), and
// buildStateMachineFrame gives the pre-boxing slot its own field (#3484
// follow-up), as for a declared local. With both frame-backed, #9737's
// one-variable mode (a capture inside a loop the recipient is declared outside
// of) is no longer withheld from a state-machine body.
//
// THE ROWS (oracle: `runAotChecked`, 200 instances each). Every row is RED on
// ce64f5520 and GREEN with the fix; each row's declared twin
// (`var g: string := $"s{n}";`) prints the same value.
//   1. the issue's repro: capture under an `if`, read after the `yield`;
//   2. the capture at the top level of the body;
//   3. the capture AFTER a `yield` that read the recipient;
//   4. the function-typed recipient;
//   5. the capture in a `for` around a `yield`;
//   6. the closure writes the recipient before the `yield`;
//   7. the closure called after two yields;
//   8. an `int` recipient captured in a `for` around a `yield`;
//   9. the capture in a `while` around a `yield`;
//  10. a function-typed recipient captured in a `for` around a `yield`;
//  11. the closure writes the recipient in a `for` around a `yield`;
//  12. row 5 under an `if`;
//  13. ASYNC: the closure writes the recipient in a `for` around an `await`
//      (heap-use-after-free on the base: #9737's shape, which #9737 left out
//      of state-machine bodies). The other async spellings are clean on the
//      base (the async frame keeps the slot), so they are not rows.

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
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;
  public static method FreshI(out x: int, n: int) x := n; end FreshI;
  public static method Gen(n: int): IEnumerable<int>
)BZL";

const char* kMain = R"BZL(
  end Gen;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do for var v in Gen(i) do sum := sum + v; end for; end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";

std::string prog(const char* body) {
    return std::string(kHeader) + body + kMain;
}

const char* kIssueRepro = R"BZL(
    FreshS(out var g, n);
    if n >= 0 then var k := lambda() => g.Length; yield return k(); end if;
    yield return g.Length;
)BZL";

const char* kFlat = R"BZL(
    FreshS(out var g, n);
    var k := lambda() => g.Length; yield return k();
    yield return g.Length;
)BZL";

const char* kCaptureAfterYield = R"BZL(
    FreshS(out var g, n);
    yield return g.Length;
    var k := lambda() => g.Length; yield return k();
)BZL";

const char* kFnRecipient = R"BZL(
    FreshN(out var h, n);
    var k := lambda() => h() + 1; yield return k();
    yield return h();
)BZL";

const char* kCaptureInFor = R"BZL(
    FreshS(out var g, n);
    for var j in 0 ..< 2 do var k := lambda() => g.Length; yield return k(); end for;
    yield return g.Length;
)BZL";

const char* kClosureWrites = R"BZL(
    FreshS(out var g, n);
    var k := lambda() => do g := g + "x"; return g.Length; end; yield return k();
    yield return g.Length;
)BZL";

const char* kTwoYieldsAfter = R"BZL(
    FreshS(out var g, n);
    var k := lambda() => g.Length; yield return k(); yield return k();
    yield return g.Length;
)BZL";

const char* kIntInFor = R"BZL(
    FreshI(out var g, n);
    for var j in 0 ..< 2 do var k := lambda() => g + 1; yield return k(); end for;
    yield return g;
)BZL";

const char* kWhileAroundYield = R"BZL(
    FreshS(out var g, n);
    var j := 0;
    while j < 3 do var k := lambda() => g.Length; yield return k(); j := j + 1; end while;
    yield return g.Length;
)BZL";

const char* kFnInFor = R"BZL(
    FreshN(out var h, n);
    for var j in 0 ..< 2 do var k := lambda() => h() + j; yield return k(); end for;
    yield return h();
)BZL";

const char* kClosureWritesInFor = R"BZL(
    FreshS(out var g, n);
    for var j in 0 ..< 2 do var k := lambda() => do g := g + "x"; return g.Length; end; yield return k(); end for;
    yield return g.Length;
)BZL";

const char* kInForUnderIf = R"BZL(
    FreshS(out var g, n);
    if n >= 0 then for var j in 0 ..< 2 do var k := lambda() => g.Length; yield return k(); end for; end if;
    yield return g.Length;
)BZL";

const char* kAsyncClosureWritesInFor = R"BZL(
module M;
import System;
public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static async method Tick(): Task<int>
    return 1;
  end Tick;
  public static async method Use(n: int): Task<int>
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 2 do var k := lambda() => do g := g + "x"; return g.Length; end; r := r + k() + await Tick(); end for;
    return r + g.Length;
  end Use;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Use(i).Result; end for;
    Console.WriteLine(sum); return 0;
  end Main;
end Program;
)BZL";


// fix-forward #9742 rows. #9742 first let a state-machine body take #9737's
// one-cell mode, but `redirectSlotToCellHolder` declines such a body, so an
// access emitted BEFORE the capture site in a loop pass (a re-passed `out g`,
// a `ref g`) kept writing the pre-boxing slot on the next pass and released
// the value the cell still named: heap-use-after-free in the closure on
// 178de0e68 (ASan-clean on its parent). The one-cell mode is now admitted
// there only while the slot's sole non-entry user was its declaring call. Since
// #6279 the redirection works in such a body and the mode is always admitted.
// Expected values: each pass's closure reads the value the pass's re-pass
// left (§22.3 copy-out, §27.5), and the read after the loop the last one.
const char* kAsyncHeader = R"BZL(
module M;
import System;
public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method Bump(ref x: string) x := x + "!"; end Bump;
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

const char* kAsyncRepassOutBeforeCapture = R"BZL(
    FreshS(out var g, n);
    for var j in 0 ..< 3 do FreshS(out g, n + 1000 * j); var k := lambda() => g.Length; r := r + await Tick() + k(); end for;
    return r + g.Length;
)BZL";

const char* kAsyncRefBeforeCapture = R"BZL(
    FreshS(out var g, n);
    for var j in 0 ..< 3 do Bump(ref g); var k := lambda() => g.Length; r := r + await Tick() + k(); end for;
    return r + g.Length;
)BZL";

const char* kAsyncRepassOutBeforeCaptureAwaitBeforeLoop = R"BZL(
    FreshS(out var g, n);
    var t := await Tick();
    for var j in 0 ..< 3 do FreshS(out g, n + 1000 * j); var k := lambda() => g.Length; r := r + t + k(); end for;
    return r + g.Length;
)BZL";

const char* kIterHeaderRef = R"BZL(
module M;
import System;
public class Program
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method Bump(ref x: string) x := x + "!"; end Bump;
  public static method Gen(n: int): IEnumerable<int>
)BZL";

std::string iterRefProg(const char* body) {
    return std::string(kIterHeaderRef) + body + kMain;
}

const char* kIterRepassOutBeforeCapture = R"BZL(
    FreshS(out var g, n);
    for var j in 0 ..< 3 do FreshS(out g, n + 1000 * j); var k := lambda() => g.Length; yield return k(); end for;
    yield return g.Length;
)BZL";

const char* kIterRefBeforeCapture = R"BZL(
    FreshS(out var g, n);
    for var j in 0 ..< 3 do Bump(ref g); var k := lambda() => g.Length; yield return k(); end for;
    yield return g.Length;
)BZL";

}  // namespace

// Row 1: the issue's repro. Per instance: 2 * L(n), L(m) = digits(m) + 1.
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           issue_repro_capture_under_if_read_after_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kIssueRepro)), "1380\n");
}

// Row 2.
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           capture_at_top_level_read_after_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kFlat)), "1380\n");
}

// Row 3.
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           capture_after_a_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kCaptureAfterYield)), "1380\n");
}

// Row 4. Per instance: (n + 1) + n.
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           fn_recipient_read_after_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnRecipient)), "40000\n");
}

// Row 5. Per instance: 3 * L(n).
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           capture_in_for_around_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kCaptureInFor)), "2070\n");
}

// Row 6. Per instance: 2 * (L(n) + 1).
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           closure_writes_then_read_after_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kClosureWrites)), "1780\n");
}

// Row 7. Per instance: 3 * L(n).
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           closure_called_after_two_yields_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kTwoYieldsAfter)), "2070\n");
}

// Row 8. Per instance: 2 * (n + 1) + n.
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           int_recipient_capture_in_for_around_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kIntInFor)), "60100\n");
}

// Row 9. Per instance: 4 * L(n).
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           capture_in_while_around_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kWhileAroundYield)), "2760\n");
}

// Row 10. Per instance: n + (n + 1) + n.
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           fn_recipient_capture_in_for_around_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnInFor)), "59900\n");
}

// Row 11. Per instance: (L(n) + 1) + (L(n) + 2) + (L(n) + 2): ONE variable
// across the passes (§22.4), the closure's writes visible after it (§27.5).
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           closure_writes_in_for_around_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kClosureWritesInFor)), "3070\n");
}

// Row 12. Per instance: 3 * L(n).
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           capture_in_for_under_if_around_yield_spec_22_4_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kInForUnderIf)), "2070\n");
}

// Row 13 (async). Per call: (L(n) + 1 + 1) + (L(n) + 2 + 1) + (L(n) + 2).
BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           async_closure_writes_in_for_around_await_spec_22_4_27_5_30_1) {
    BEZEL_EXPECT_EQ(runOut(kAsyncClosureWritesInFor), "3470\n");
}

BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           async_out_repassed_before_capture_in_for_spec_22_3_27_5_30_1) {
    BEZEL_EXPECT_EQ(runOut(asyncProg(kAsyncRepassOutBeforeCapture)), "4290\n");
}

BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           async_ref_before_capture_in_for_spec_22_3_27_5_30_1) {
    BEZEL_EXPECT_EQ(runOut(asyncProg(kAsyncRefBeforeCapture)), "5160\n");
}

BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           async_out_repassed_before_capture_await_before_loop_spec_22_3_27_5_30_1) {
    BEZEL_EXPECT_EQ(
        runOut(asyncProg(kAsyncRepassOutBeforeCaptureAwaitBeforeLoop)),
        "4290\n");
}

BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           iterator_out_repassed_before_capture_in_for_spec_22_3_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(iterRefProg(kIterRepassOutBeforeCapture)), "3690\n");
}

BEZEL_TEST(codegen_out_var_capture_iterator_9742,
           iterator_ref_before_capture_in_for_spec_22_3_27_5_29_3) {
    BEZEL_EXPECT_EQ(runOut(iterRefProg(kIterRefBeforeCapture)), "4560\n");
}
