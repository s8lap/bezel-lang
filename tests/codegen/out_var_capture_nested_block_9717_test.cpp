// Codegen — issue #9717: an inline `out var` recipient of `string` or function
// type, captured by a lambda inside a NESTED block (an `if` arm, a loop body)
// and then read AFTER that block, read a released value (staging) or a null
// one (once #9691 moved the slot's reference into the capture cell).
//
// THE RULE.
//   §22.4 (v0.360), *`out var` declarations*: "`out var name` declares a new
//     variable inline", so the recipient is an ordinary local whose scope is
//     the enclosing block, and it outlives any block nested in that one.
//   §27.5 (v0.360), *Capture*: "Modifications to a captured variable inside
//     the lambda are visible outside, and vice versa."
//   §28.9 (v0.360), *Runtime-managed types*: every reference to a string or a
//     function value is given back exactly once.
//
// THE DEFECT. A `var` statement records its declaration's scope depth
// (`recordDeclScopeDepth`, #969), and that depth is what tells a capture in a
// deeper block that the local outlives the block: the capture cell's free and
// its content's release are deferred to the local's own scope end. The inline
// `out` recipient recorded no depth, so the capture cell was freed — and its
// content released by the env destructor — at the INNER block's end, and the
// read after the block loaded the moved-from pre-boxing slot (null). A capture
// inside a loop the recipient is declared OUTSIDE of moved the reference out of
// the slot on the loop's first pass, so the second pass seeded its fresh cell
// from null.
//
// THE FIX. The inline-`out` slot creators record the declaration's depth as
// lowerLocalDecl does; the move happens only when no loop lies between the
// declaration and the capture; and the deferred content release nulls the
// recipient's pre-boxing slot so the next execution of the introducing call
// (its release-of-prior) does not give the same reference back again.
//
// THE ROWS (oracle: `runAotChecked`, 200 calls or passes each). Each is RED on
// r30-c1 (be50060ee) and GREEN, leak-free, with the fix. The declared-local
// twin of every row (`var g := $"s{n}";`) is green on r30-c1.
//   1. the issue's repro: `string`, capture in an `if`, read after it (SEGV);
//   2. the function-typed spelling (SEGV);
//   3. the read in the GRAND-PARENT block (SEGV);
//   4. a `string` WRITE after the block (leaks every value on base);
//   5. a function-typed write after the block (leak on base);
//   6. the recipient declared in a loop body, the read after the `if` (SEGV);
//   7. the capture in a `for` loop, the read after it (SEGV);
//   8. the function-typed spelling of 7 (SEGV);
//   9. the capture in a `while` loop's `if` (SEGV);
//  10. declared in an outer loop body, captured in an inner loop (SEGV);
//  11. the function-typed spelling of 10 (SEGV);
//  12. row 10 with a write after the inner loop (SEGV);
//  13. the CONSTRUCTOR-call spelling `new W(out var g, n)` of row 1 (SEGV).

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
    if n >= 0 then var k := lambda() => g.Length; r := k(); end if;
    return r + g.Length;
  end Use;
)BZL";

const char* kFnNestedIf = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshN(out var h, n);
    if n >= 0 then var k := lambda() => h(); r := k(); end if;
    return r + h();
  end Use;
)BZL";

const char* kGrandParentRead = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    if n >= 0 then
      if n >= 0 then var k := lambda() => g.Length; r := k(); end if;
      r := r + g.Length;
    end if;
    return r + g.Length;
  end Use;
)BZL";

const char* kStringWriteAfter = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    if n >= 0 then var k := lambda() => g.Length; r := k(); end if;
    g := $"t{n}{n}";
    return r + g.Length;
  end Use;
)BZL";

const char* kFnWriteAfter = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshN(out var h, n);
    if n >= 0 then var k := lambda() => h(); r := k(); end if;
    h := lambda() => n + 1;
    return r + h();
  end Use;
)BZL";

const char* kInLoopNestedRead = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    for var j in 0 ..< 2 do
      FreshS(out var g, n);
      if n >= 0 then var k := lambda() => g.Length; r := r + k(); end if;
      r := r + g.Length;
    end for;
    return r;
  end Use;
)BZL";

const char* kReadAfterForLoop = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    for var j in 0 ..< 3 do var k := lambda() => g.Length; r := r + k(); end for;
    return r + g.Length;
  end Use;
)BZL";

const char* kFnReadAfterForLoop = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshN(out var h, n);
    for var j in 0 ..< 3 do var k := lambda() => h(); r := r + k(); end for;
    return r + h();
  end Use;
)BZL";

const char* kWhileLoop = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    FreshS(out var g, n);
    var j := 0;
    while j < 2 do
      if n >= 0 then var k := lambda() => g.Length; r := r + k(); end if;
      j := j + 1;
    end while;
    return r + g.Length;
  end Use;
)BZL";

const char* kInnerLoopCapture = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    for var i in 0 ..< 2 do
      FreshS(out var g, n + i);
      for var j in 0 ..< 3 do var k := lambda() => g.Length; r := r + k(); end for;
      r := r + g.Length;
    end for;
    return r;
  end Use;
)BZL";

const char* kFnInnerLoopCapture = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    for var i in 0 ..< 2 do
      FreshN(out var h, n + i);
      for var j in 0 ..< 3 do var k := lambda() => h(); r := r + k(); end for;
      r := r + h();
    end for;
    return r;
  end Use;
)BZL";

const char* kInnerLoopCaptureWriteAfter = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    for var i in 0 ..< 2 do
      FreshS(out var g, n + i);
      for var j in 0 ..< 3 do var k := lambda() => g.Length; r := r + k(); end for;
      g := $"t{n}{n}";
      r := r + g.Length;
    end for;
    return r;
  end Use;
)BZL";

const char* kCtorOutVar = R"BZL(
  public static method Use(n: int): int
    var r := 0;
    var w := new W(out var g, n);
    if n >= 0 then var k := lambda() => g.Length; r := k(); end if;
    return r + g.Length + w.V - n;
  end Use;
)BZL";

const char* kCtorClass = R"BZL(
module M;
import System;
public class W
  public V: int;
  public constructor(out x: string, n: int) x := $"s{n}"; V := n; end constructor;
end W;
public class Program
)BZL";

}  // namespace

// Row 1. On r30-c1: SEGV (null deref of the moved-from slot).
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           string_out_var_captured_in_if_read_after_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kIssueRepro)), "1380\n");
}

// Row 2. On r30-c1: SEGV.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           fn_out_var_captured_in_if_read_after_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnNestedIf)), "39800\n");
}

// Row 3. On r30-c1: SEGV.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           string_out_var_captured_two_blocks_deep_read_in_each_spec_22_4_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kGrandParentRead)), "2070\n");
}

// Row 4. On r30-c1: prints 1870 but leaks two strings per call.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           string_out_var_captured_in_if_written_after_spec_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kStringWriteAfter)), "1870\n");
}

// Row 5. On r30-c1: prints 40000 but leaks the function values.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           fn_out_var_captured_in_if_written_after_spec_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnWriteAfter)), "40000\n");
}

// Row 6. On r30-c1: SEGV.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           loop_body_out_var_captured_in_if_read_after_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kInLoopNestedRead)), "2760\n");
}

// Row 7. On r30-c1: SEGV in the closure on the loop's second pass.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           string_out_var_captured_in_for_loop_read_after_spec_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kReadAfterForLoop)), "2760\n");
}

// Row 8. On r30-c1: SEGV in the closure on the loop's second pass.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           fn_out_var_captured_in_for_loop_read_after_spec_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnReadAfterForLoop)), "79600\n");
}

// Row 9. On r30-c1: SEGV in the closure on the loop's second pass.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           string_out_var_captured_in_while_loop_if_read_after_spec_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kWhileLoop)), "2070\n");
}

// Row 10. On r30-c1: SEGV in the closure on the inner loop's second pass.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           outer_loop_body_out_var_captured_in_inner_loop_spec_22_3_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kInnerLoopCapture)), "5528\n");
}

// Row 11. On r30-c1: SEGV in the closure on the inner loop's second pass.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           outer_loop_body_fn_out_var_captured_in_inner_loop_spec_22_3_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kFnInnerLoopCapture)), "160000\n");
}

// Row 12. On r30-c1: SEGV in the closure on the inner loop's second pass.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           inner_loop_capture_then_write_after_spec_22_3_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kInnerLoopCaptureWriteAfter)), "6506\n");
}

// Row 13. On r30-c1: SEGV.
BEZEL_TEST(codegen_out_var_capture_nested_block_9717,
           ctor_out_var_captured_in_if_read_after_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(std::string(kCtorClass) + kCtorOutVar + kMain),
                    "1380\n");
}
