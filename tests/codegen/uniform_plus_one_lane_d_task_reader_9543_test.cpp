// #9543 lane D (R44 campaign `uniform-plus-one`): the READER of a `Task<Object>`
// result that holds a function value.
//
// THE RULE. §30.5 (v0.361), Pattern A: "the task owns any class-typed result it
// produces" and "every awaiter receives a borrow of the same underlying result";
// §28.2 keeps an explicit `Dispose()` of the borrowed-from task permitted while
// the borrow lives; §28.9: function values are runtime-managed and "carry no
// disposal obligation". So the function value an awaiter read must stay callable
// for as long as the awaiter holds it, whoever disposes the task and whenever,
// and the closure must be released exactly once.
//
// WHAT EACH ROW PINS. The task keeps a reference of its own (the frozen rows in
// uniform_plus_one_lane_d_task_9543_test.cpp) and the reader keeps one of ITS
// own, so the order of the task's disposal and the reader's last use does not
// matter. Each row is a shape in which the task dies while a reader still holds
// the value (the third: while the reader's suspended frame does):
//   * RED on r30-c1 by a LEAK (the read disowned the task's reference and
//     nobody released it: LeakSanitizer, 200 closures);
//   * RED by a USE-AFTER-FREE under a reader that borrows the task's reference
//     instead of taking its own (the three refuted attempts: reviews
//     rev2-c12-laneD, rev3-c24-laneD).
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations, and
// the arithmetic the program fixes.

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

}  // namespace

// The task is disposed explicitly BEFORE the reader's last use (§28.2 permits
// it). sum of k, k = 0..199 = 19900.
static const char* k_task_disposed_before_the_readers_last_use = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      using var tk := Program.A(i);
      var o := await tk;
      tk.Dispose();
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_reader_9543,
           task_disposed_before_the_readers_last_use_keeps_the_function_value_callable_spec_28_2_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_task_disposed_before_the_readers_last_use), "19900\n");
}

// The reader is an ASYNC LAMBDA awaiting a CAPTURED `using var` task; the outer
// frame disposes the task while the lambda's frame is suspended holding the
// value. 2 * sum of k = 39800.
static const char* k_async_lambda_reader_outlives_the_outer_frames_dispose = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      using var tk := Program.A(i);
      var al := async lambda(): Task<int> => do
        var o := await tk;
        await Task.Delay(1);
        return (o as Fn)!() + (o as Fn)!();
      end;
      var p := al();
      if i >= 0 then tk.Dispose(); end if;
      t := t + await p;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_reader_9543,
           async_lambda_reader_of_a_captured_task_outlives_the_outer_frames_dispose_spec_28_2_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_async_lambda_reader_outlives_the_outer_frames_dispose), "39800\n");
}

// No explicit dispose at all: the async lambda's task is never awaited, so the
// iteration's scope end disposes the captured task while the lambda's frame is
// still suspended holding the value. One per iteration = 200.
static const char* k_async_lambda_reader_never_awaited_outlives_the_scope_end = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    for var i in 0 ..< 200 do
      using var tk := Program.A(i);
      var al := async lambda(): Task<int> => do
        var o := await tk;
        await Task.Delay(1);
        return (o as Fn)!() + (o as Fn)!();
      end;
      var p := al();
      t := t + 1;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_reader_9543,
           async_lambda_reader_never_awaited_outlives_the_captured_tasks_scope_end_spec_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_async_lambda_reader_never_awaited_outlives_the_scope_end), "200\n");
}
