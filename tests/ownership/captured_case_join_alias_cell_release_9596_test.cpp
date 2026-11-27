// Regression test for issue #9596 — a CAPTURED `case`-expression join whose
// arms are `Array` element reads leaked its 8 B capture-cell box on every
// iteration (1600 B over 200 iterations). A REGRESSION of #9364 (c7c56f921):
// that fix made the CAPTURED nullable alias an OWNED ALIAS, and #9472's
// `case`-join admission made the `case` join over element reads one too.
//
// THE RULE. §28.9 (v0.360): a function value is runtime-managed — every
// holder gives back exactly the reference IT took. §27.5 (v0.360): a
// captured variable is shared by reference, in a heap cell, so the cell is
// reclaimed exactly once when the last holder lets go.
//
// THE DEFECT. Two classifications of the same local disagreed — the same
// shape #9364 fixed for the plain element read.
//
//   1. `collectClosureReleaseEligible` (src/codegen/LlvmBackend_Setup.cpp)
//      admits a nullable function-typed local bound from a `case` join over
//      borrowed arms as an OWNED ALIAS (`closureAliasOwned_` — the #9327 arm
//      as extended by #9472): it takes its own reference at the bind.
//
//   2. `demoteSourcesOfUnconfinedAliases` (#8479) then asks — for every
//      candidate — "is this local a SOURCE of that owned alias?", and the
//      question is `ClosureEscapeWalker::containsTargetAnywhere(alias's
//      initializer)`. That predicate enumerated the `if`-expression's
//      branches and the `??` join's operands, but NOT the `case`
//      expression's arms, so for a `case` join it answered "NOT PROVEN
//      ABSENT" (= true) for EVERY candidate. The demotion therefore moved
//      EVERY candidate — including the CAPTURING lambda's own binding — out
//      of `closureReleaseEligible_`.
//
//   3. `collectCellFreeEligible` reads `closureReleaseEligible_` to decide
//      "is this lambda non-escaping?", so the capturing lambda was
//      classified ESCAPING, the captured local never entered
//      `cellFreeEligible_`, and its capture cell was reclaimed by NOBODY:
//      the 8 B box leaked on every iteration.
//
// THE FIX. `containsTargetAnywhere` enumerates the `case` expression's own
// children (the scrutinee, each arm's guard, each arm's result) — §19.2
// (v0.360) makes the `case` result follow the arm-meet rule, "identical to
// `??` and the `if` expression", so the `case` join is read exactly as those
// two joins already were. A BLOCK-form arm carries statements, which this
// helper deliberately does not walk, so it keeps the conservative answer.
//
// ORACLE. `runAotChecked` (the checked AOT path: AddressSanitizer over the
// generated module + LeakSanitizer at exit). A plain `runAot` does not set
// `opts.sanitizeAddress`, so it would be GREEN on the base and pin nothing.
// Each loop runs 200x so a per-iteration leak cannot hide under sanitizer
// noise, and each row asserts the program's own stdout and exit code.
//
// per §28.9, §27.5, §19.2, v0.360 (issue #9596)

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

// LeakSanitizer counted nothing and AddressSanitizer did not fire.
void assertNoSanitizerReport(const JitResult& r) {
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

// The program compiled, the sanitizer leg really ran (a toolchain SKIP fails
// the row), it exited normally with the exact expected output, and neither
// sanitizer fired.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoSanitizerReport(r);
}

}  // namespace

// ROW 1 — THE ISSUE'S OWN REPRO (verbatim): a `case` join whose arms are
// `Array` element reads, captured by a lambda.
//
// The join picks `arr[0]` on an even iteration and `arr[1]` on an odd one,
// so `h()` is 3 and 4: 100 * 3 + 100 * 4 = 700.
//
// RED on the base: "SUMMARY: AddressSanitizer: 1600 byte(s) leaked in 200
// allocation(s)" — the 8 B capture-cell box, once per iteration.
BEZEL_TEST(captured_case_join_alias_cell_release_9596,
           issue_repro_captured_case_join_cell_released_spec_28_9) {
    const std::string src = R"BZL(
module P;
import System;
import System.Collections;
public class Box
  public f: (() -> int)? := lambda() => 7;
end Box;
public class Program
  public static method Main(): int
    var acc := 0;
    for var i in 0..<200 do
      using var arr: Array<(() -> int)?> := new Array<(() -> int)?>();
      arr.Add(lambda() => 2);
      arr.Add(lambda() => 3);
      var g := (case i mod 2 of 0 => arr[0], _ => arr[1]);
      var h := lambda() => g!() + 1;
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "700\n");
}

// ROW 2 — the THREE-ARM `case` join over the same element reads. The arm
// count is not what makes the difference: the `case` EXPRESSION is.
//
// `arr[0]` on i mod 3 == 0 (67 iterations), `arr[1]` on i mod 3 == 1 (67) and
// `arr[2]` otherwise (66): 67 * 3 + 67 * 4 + 66 * 6 = 865.
//
// RED on the base: the same 1600 B / 200 allocations.
BEZEL_TEST(captured_case_join_alias_cell_release_9596,
           three_arm_case_join_captured_cell_released_spec_28_9) {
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
      arr.Add(lambda() => 5);
      var g := (case i mod 3 of 0 => arr[0], 1 => arr[1], _ => arr[2]);
      var h := lambda() => g!() + 1;
      arr.Clear();
      acc := acc + h();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "865\n");
}

// ROW 3 — the NAMED BOUNDARY CONTROL: the same `case` join over the same
// element reads, UNCAPTURED, and READ after the array released its elements.
//
// §28.9 (v0.360): the alias owns its own reference from the bind, so
// `arr.Clear()` (which gives back the ARRAY's reference to the element)
// leaves the local's reference alive: the read is sound. 100 * 2 + 100 * 3 =
// 500.
//
// It is RED under the plausible wrong fix "the `case` join's result is a
// FORWARDED BORROW of the array's element instead of an OWNED ALIAS" — which
// is exactly what the `if`-expression spelling of the same program does
// today (measured: its uncaptured twin is a heap-use-after-free). The alias
// would then name a value the array released.
BEZEL_TEST(captured_case_join_alias_cell_release_9596,
           uncaptured_case_join_alias_owns_its_reference_spec_28_9) {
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
      var g := (case i mod 2 of 0 => arr[0], _ => arr[1]);
      arr.Clear();
      acc := acc + g!();
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "500\n");
}

// ROW 4 — the second named BOUNDARY CONTROL: the plain uncaptured `case`
// join, not read at all. The leak needs the CAPTURE (the capture is what
// makes the local a captured CELL, and the cell is what the scope-end free
// reclaims), so this shape is clean on the base and must stay clean.
//
// It is RED under the plausible wrong fix "the `case` join's result is
// given its own reference per ARM (the `if` path's per-arm mint) while the
// alias admission stays": the join's result would then hold TWO references
// to the element and the alias's scope-end release gives back only one —
// the 64 B closure leaks on every iteration.
BEZEL_TEST(captured_case_join_alias_cell_release_9596,
           uncaptured_case_join_leaks_nothing_spec_28_9) {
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
      var g := (case i mod 2 of 0 => arr[0], _ => arr[1]);
      arr.Clear();
      acc := acc + 1;
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
)BZL";
    expectClean(runAotChecked(src), "200\n");
}
