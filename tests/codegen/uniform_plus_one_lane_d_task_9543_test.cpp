// FROZEN tests-first contract for #9543 (R44 campaign `uniform-plus-one`).
// Lane D - Task<Object> result holding a function value (S30).
//
// STATUS: every row below is RED on r30-c1 BY DESIGN (milestone step 1, CLAUDE.md
// "Per-milestone workflow"). This file is NOT picked before gate 2; the R44 lane
// that pairs these sinks turns the rows GREEN without editing them (a row may only
// change for an explained test bug).
//
// THE RULE. §28.9 (v0.360), *Runtime-managed types*: function-typed values are
// runtime-managed - "regardless of whether they capture" - and "carry no disposal
// obligation"; the runtime manages the closure object. So a function value stored
// into a container, box, record, choice or task result must stay callable for as
// long as the holder holds it, and the closure must be released exactly once when
// the holder lets go. §28.3.8 (v0.360) lists the function-typed holders. A store of
// a BORROWED function value (a read of a field of a holder that dies first) that
// takes no reference of its own is a use-after-free; a store of a FRESH (+1) lambda
// that nobody releases is a leak. Which values are admitted is §28.3.8's rule: the
// lambdas here capture only `int`s, so they are admitted at every holder.
//
// THE ORACLE (decided by the spec, not by any prototype). `runAotChecked`
// (generated-code ASan + LSan). A row passes iff the program compiles, runs to
// exit 0 with no sanitizer finding, and prints the arithmetic the spec fixes:
//   BORROWED rows: H(k) holds `lambda() => k + 1`, k = 0..199: sum = 20100.
//   FRESH rows:    the stored lambda is `lambda() => k` (or `i`): sum = 19900.
// Leak rows loop 200x so LeakSanitizer fires (a one-shot leak is vacuous).
//
// PROVENANCE. Census /var/tmp/bezel-scratch/r43-c120-9543-census (sinks.tsv),
// corrected by review r43-rev-c120-9543-census: the producer leg of S20 and S31 is
// CLEAN on base and is therefore NOT a row. Each program is the census probe split
// into a borrowed-only and a fresh-only program, so each row fails for ONE reason.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory error
// fired; a marker otherwise (a sanitizer abort produces no stdout, so it can never
// be mistaken for "printed the wrong value").
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// S30: an async method returns `Task<Object>` whose result is a BORROWED function value (`h.cb` boxed at Object in an `Object` local, `h` dying at method end); per §30.5 every awaiter receives a borrow of the one result and disposing the task disposes it (Pattern A). RED on base: heap-use-after-free.
static const char* k_task_object_result_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static async method A(k: int): Task<Object>
    var h := new H(k);
    var o: Object := h.cb;
    return o;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      using var tk := Program.A(i);
      var o := await tk;
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_9543,
           task_object_result_borrowed_function_value_stays_callable_after_its_holder_dies_spec_30_5_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_task_object_result_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S30: an async method returns a FRESH lambda at `Task<Object>`; disposing the task (`using var tk`) must release the result (§30.5). RED on base: LeakSanitizer (600 allocations).
static const char* k_task_object_result_fresh_function_value_is_released_with_the_task = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      using var tk := Program.A(i);
      var o := await tk;
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_9543,
           task_object_result_fresh_function_value_is_released_with_the_task_spec_30_5_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_task_object_result_fresh_function_value_is_released_with_the_task), "19900\n");
}
