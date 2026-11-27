// Codegen — issue #9691: an inline `out var` recipient CAPTURED by a lambda
// kept ONE capture cell for every execution of its declaration, seeded on the
// first pass, while each later pass's call wrote the pre-boxing slot the
// closure no longer read.
//
// THE RULE.
//   §22.4 (v0.360), *`out var` declarations*: "`out var name` declares a new
//     variable inline".
//   §27.5 (v0.360), *Capture*: every local declared inside a loop's body is
//     fresh per iteration — each execution of its declaration binds a fresh
//     variable, so a lambda formed after it captures THAT execution's
//     variable; and "Modifications to a captured variable inside the lambda
//     are visible outside, and vice versa."
//   §22.3 (v0.360), *`out` is copy-out-on-normal-return*: the value the
//     callee leaves in the formal is the one the caller's location holds.
//   §28.9 (v0.360), *Runtime-managed types*: every reference to a string or a
//     function value is given back exactly once.
//
// THE DEFECT. The recipient's slot is written by the CALLEE through the
// hidden reference, so no store into it sits in the capture site's block, and
// `boxLocalSlot`'s current-block heuristic never saw a re-initialisation: it
// chose the GUARDED cell (seeded once). MEASURED on r30-c1 (69cb5b745) under
// `bezelc --sanitize=address`: the function-typed spelling reads the closure
// the next pass's callee already released (heap-use-after-free since #9551),
// the `int` and class-borrow spellings print the first iteration's value on
// every pass, the `out owned` class spelling segfaults, the string spelling
// aborts with "refcount over-release (string)", and the non-loop spelling
// leaks the function value (the slot's reference and the capture's retain
// both stay outstanding).
//
// THE FIX. Every inline-`out` slot creator records the slot as a declared
// local (fresh cell per execution of the declaration), and the first capture
// of a `string` / function-typed recipient MOVES the slot's reference into the
// cell it seeded (the slot is nulled), so the env destructor gives back the
// one reference the callee stored and the next pass's release-of-prior sees
// null.
//
// THE ROWS (oracle: `runAotChecked`). Each is RED on r30-c1 and GREEN,
// leak-free, with the fix.
//   1. the issue's shape, five passes (wrong value / UAF on base);
//   2. the same over 200 passes;
//   3. an `int` recipient (stale value on base);
//   4. a class BORROW recipient (stale value on base);
//   5. an `out owned` class recipient (SIGSEGV on base);
//   6. a `string` recipient over 200 passes (over-release on base);
//   7. a `string` recipient captured by TWO lambdas (over-release on base);
//   8. the NON-loop shape in a helper called 200 times (leak on base);
//   9. a NESTED lambda reading the recipient (UAF on base);
//  10. the recipient re-filled by `out g` AFTER the capture: the closure sees
//      the new value (§27.5 sharing; UAF on base).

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
public class Box
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Box;
public class Hold
  public owned A: Box; public owned B: Box;
  public constructor() A := new Box(10); B := new Box(20); end constructor;
end Hold;
public class Program
  public static method FreshN(out x: () -> int, n: int) x := lambda() => n; end FreshN;
  public static method FreshS(out x: string, n: int) x := $"s{n}"; end FreshS;
  public static method FreshI(out x: int, n: int) x := n; end FreshI;
  public static method Pick(out x: Box, h: Hold, n: int) if n mod 2 = 0 then x := h.A; else x := h.B; end if; end Pick;
  public static method Make(out owned x: Box, n: int) x := new Box(n); end Make;
)BZL";

std::string prog(const char* body) {
    return std::string(kHeader) + body + "end Program;\n";
}

const char* kLoopFive = R"BZL(
  public static method Main(): int
    for var i in 0 ..< 5 do
      FreshN(out var g, i); var k2 := lambda() => g() + 1; Console.WriteLine(k2());
    end for;
    return 0;
  end Main;
)BZL";

const char* kLoop200 = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      FreshN(out var g, i); var k2 := lambda() => g() + 1; sum := sum + k2();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL";

const char* kInt = R"BZL(
  public static method Main(): int
    for var i in 0 ..< 5 do
      FreshI(out var g, i); var k2 := lambda() => g * 10; Console.WriteLine(k2());
    end for;
    return 0;
  end Main;
)BZL";

const char* kClassBorrow = R"BZL(
  public static method Main(): int
    var h := new Hold();
    for var i in 0 ..< 4 do
      Pick(out var b, h, i); var k2 := lambda() => b.V; Console.WriteLine(k2());
    end for;
    return 0;
  end Main;
)BZL";

const char* kOwnedClass = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      Make(out var b, i); var k2 := lambda() => b.V; sum := sum + k2();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL";

const char* kString200 = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      FreshS(out var g, i); var k2 := lambda() => g.Length; sum := sum + k2();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL";

const char* kStringTwoCapturers = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      FreshS(out var g, i); var k1 := lambda() => g.Length; var k2 := lambda() => g.Length * 2; sum := sum + k1() + k2();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL";

const char* kNonLoopHelper = R"BZL(
  public static method Use(n: int): int
    FreshN(out var g, n); var k2 := lambda() => g() + 1; return k2();
  end Use;
  public static method UseS(n: int): int
    FreshS(out var g, n); var k2 := lambda() => g.Length; return k2();
  end UseS;
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do sum := sum + Use(i) + UseS(i); end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL";

const char* kNestedLambda = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      FreshN(out var g, i); var k2 := lambda() => do var inner := lambda() => g() * 10; return inner(); end; sum := sum + k2();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL";

const char* kRefillAfterCapture = R"BZL(
  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      FreshN(out var g, i); var k2 := lambda() => g(); FreshN(out g, 100 + i); sum := sum + k2();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
)BZL";

}  // namespace

// Row 1. On r30-c1: heap-use-after-free on the second pass.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_var_closure_capture_sees_each_pass_value_spec_22_4_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kLoopFive)), "1\n2\n3\n4\n5\n");
}

// Row 2. On r30-c1: heap-use-after-free.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_var_closure_capture_200_passes_leak_free_spec_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kLoop200)), "20100\n");
}

// Row 3. On r30-c1: "0" on every pass (the first pass's value).
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_var_int_capture_sees_each_pass_value_spec_22_4_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kInt)), "0\n10\n20\n30\n40\n");
}

// Row 4. On r30-c1: "10" on every pass.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_var_class_borrow_capture_sees_each_pass_value_spec_22_4_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kClassBorrow)), "10\n20\n10\n20\n");
}

// Row 5. On r30-c1: SIGSEGV.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_owned_var_class_capture_sees_each_pass_value_spec_22_4_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kOwnedClass)), "19900\n");
}

// Row 6. On r30-c1: "refcount over-release (string)", exit 134.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_var_string_capture_is_released_once_spec_22_3_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kString200)), "690\n");
}

// Row 7. On r30-c1: "refcount over-release (string)", exit 134.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_var_string_two_capturers_is_released_once_spec_27_5_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kStringTwoCapturers)), "2070\n");
}

// Row 8. On r30-c1: the function value leaks on every call.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           non_loop_out_var_capture_gives_the_reference_back_spec_22_3_28_9) {
    BEZEL_EXPECT_EQ(runOut(prog(kNonLoopHelper)), "20790\n");
}

// Row 9. On r30-c1: heap-use-after-free.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           loop_out_var_nested_lambda_capture_sees_each_pass_value_spec_27_5) {
    BEZEL_EXPECT_EQ(runOut(prog(kNestedLambda)), "199000\n");
}

// Row 10. On r30-c1: heap-use-after-free.
BEZEL_TEST(codegen_out_var_capture_fresh_cell_9691,
           out_refill_after_capture_is_visible_to_the_closure_spec_27_5_22_3) {
    BEZEL_EXPECT_EQ(runOut(prog(kRefillAfterCapture)), "39900\n");
}
