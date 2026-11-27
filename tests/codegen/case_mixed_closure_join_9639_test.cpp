// Regression tests for issue #9639 — a `case` EXPRESSION whose arms MIX a +1
// closure PRODUCER (a fresh closure literal) with a BORROW (an element read
// of a built-in collection, a local, a `null` literal, a `throw`) gave the
// join no single ownership: the producer arm's 64 B cell leaked, and a
// nullable local bound from the join took no reference of its own for the
// borrowed arm, so a read after the source `Array`'s `Clear()` was a heap
// use-after-free.
//
// SPEC. §19.2 (v0.360): "In expression position, the ownership of the `case`
// result follows the arm-meet rule of §28.3's producers table — identical to
// `??` and the `if` expression (§20)". §28.9 (v0.360): "Runtime management
// governs the *function value itself* — the heap-allocated closure object
// that backs it", so every holder gives back exactly the reference it took.
// The `if` spelling is #9257's mixed-arm shape (`isMixedArmClosureConditional`:
// the borrow arm is retained in its own block so the merge carries +1 on
// every path); the `case` spelling had no such answer.
//
// THE FIX (src/codegen/LlvmBackend_Setup.cpp, LlvmBackend_Exprs2.cpp):
// `isPlusOneClosureProducer` calls a `case` whose arms are producers and
// borrows (at least one producer) a +1 producer; `lowerCaseExpr` retains each
// non-producer arm in its own block (the same per-arm mint `lowerConditional`
// applies); the escape walk reads such an arm as a SAFE read of its source;
// and the direct-call / comparison discharge sites treat the join as a
// producer operand.
//
// ORACLE. `runAotChecked` (the AddressSanitizer pass over the generated
// module plus LeakSanitizer at exit), every row loops 200x, and every row
// asserts the program's own output.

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

void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

}  // namespace

// THE ISSUE'S LITERAL REPRO: the producer arm's 64 B cell leaks (RED on the base: 6400 B in 100 allocations).
BEZEL_TEST(case_mixed_closure_join_9639, issue_repro_case_mixes_a_fresh_closure_with_an_element_read) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (case i mod 2 of 0 => arr[0], _ => lambda() => 9);
      acc := acc + g!() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1300\n");
}

// The bound nullable local is read after `arr.Clear()`: the borrowed arm must carry a reference of its own (RED on the base: heap-use-after-free).
BEZEL_TEST(case_mixed_closure_join_9639, element_arm_then_producer_after_clear_is_not_a_use_after_free) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g: (() -> int)? := (case i mod 2 of 0 => arr[0], _ => lambda() => 7);
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "900\n");
}

// Arm order flipped: the producer arm comes first (RED on the base: heap-use-after-free).
BEZEL_TEST(case_mixed_closure_join_9639, producer_arm_first_then_element_after_clear) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      var g: (() -> int)? := (case i mod 2 of 0 => lambda() => 9, _ => arr[1]);
      arr.Clear();
      acc := acc + g!() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1400\n");
}

// A mixed `case` as an arm of an outer `case` (RED on the base: 10688 B in 167 allocations).
BEZEL_TEST(case_mixed_closure_join_9639, nested_mixed_case_inside_an_outer_case) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      var g := (case i mod 3 of 0 => lambda() => 4, 1 => (case i mod 2 of 0 => arr[0], _ => lambda() => 7), _ => lambda() => 9);
      acc := acc + g!() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1366\n");
}

// The join is ASSIGNED (`g := (case ...)`) to a nullable local, read after `Clear()` (RED on the base: heap-use-after-free).
BEZEL_TEST(case_mixed_closure_join_9639, assigned_mixed_case_after_clear) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      var g: (() -> int)? := null;
      g := (case i mod 2 of 0 => arr[0], _ => lambda() => 9);
      arr.Clear();
      acc := acc + g!() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1300\n");
}

// The join is invoked in place, `(case ...)!()`; the call discharges the merge (RED on the base: 6400 B in 100 allocations).
BEZEL_TEST(case_mixed_closure_join_9639, invoked_directly_discharges_the_merge) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      acc := acc + (case i mod 2 of 0 => arr[0], _ => lambda() => 9)!() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1300\n");
}

// A closure-typed LOCAL borrow arm with a producer arm; the source `f` keeps and releases its own reference (RED on the base: 19200 B in 300 allocations).
BEZEL_TEST(case_mixed_closure_join_9639, local_borrow_arm_and_producer_arm) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      var g: (() -> int)? := (case i mod 2 of 0 => f, _ => lambda() => 9);
      acc := acc + g!() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1600\n");
}

// A `null` arm absorbs (K7.5) beside a producer arm (RED on the base: 6400 B in 100 allocations).
BEZEL_TEST(case_mixed_closure_join_9639, null_arm_and_producer_arm) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      var g: (() -> int)? := (case i mod 2 of 0 => null, _ => lambda() => 9);
      acc := acc + (if g = null then 0 else g!()) + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1100\n");
}

// A diverging `throw` arm beside an element arm and a producer arm, read after `Clear()` (RED on the base: heap-use-after-free).
BEZEL_TEST(case_mixed_closure_join_9639, throw_arm_beside_element_and_producer_arms) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      var g: (() -> int)? := (case i mod 2 of 0 => arr[0], 1 => lambda() => 9, _ => throw new Exception("x"));
      arr.Clear();
      acc := acc + g!() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1300\n");
}

// Every arm a fresh closure: the join is one +1 producer (RED on the base: 12800 B in 200 allocations).
BEZEL_TEST(case_mixed_closure_join_9639, every_arm_a_producer) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var f: () -> int := lambda() => 5;
      var g := (case i mod 2 of 0 => lambda() => 4, _ => lambda() => 9);
      acc := acc + g() + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;

)BZL";
    expectClean(runAotChecked(src), "1500\n");
}
