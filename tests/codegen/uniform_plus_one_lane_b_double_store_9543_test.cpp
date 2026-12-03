// #9543 lane B (R44 campaign `uniform-plus-one`): the DOUBLE-STORE rows the
// lane-B review (rev-c37) asked for, beside the frozen file
// uniform_plus_one_lane_b_queue_stack_linkedlist_9543_test.cpp (not edited).
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: a function value lives
// until its last holder lets go, and each holder gives back exactly the
// reference it took. §28.11's element-slot policy puts a function type in the
// runtime-managed reference row: a Queue / Stack / LinkedList slot "stores the
// reference", so a value stored twice is held twice and released once per
// slot. A closure LOCAL stored into the container keeps its own reference
// and releases it at its scope end.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations;
// the stored lambda is `lambda() => i`, read twice per iteration: 2 * 19900.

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

// Queue<Fn>.Enqueue: the same closure local is enqueued twice and both slots are moved out by chain calls `q.Dequeue()()`. RED on base: heap-use-after-free (the escaped local's single reference is released by both chain calls).
static const char* k_queue_enqueue_of_one_function_local_twice_is_released_once_per_slot = R"BZL(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    var q := new Queue<Fn>();
    for var i in 0 ..< 200 do
      do
        var f: Fn := lambda() => i;
        q.Enqueue(f);
        q.Enqueue(f);
      end;
      t := t + q.Dequeue()() + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_double_store_9543,
           queue_enqueue_of_one_function_local_twice_is_released_once_per_slot_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_queue_enqueue_of_one_function_local_twice_is_released_once_per_slot), "39800\n");
}

// Stack<Fn>.Push: the Stack twin of the row above (`s.Pop()()` twice). RED on base: heap-use-after-free.
static const char* k_stack_push_of_one_function_local_twice_is_released_once_per_slot = R"BZL(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    var q := new Stack<Fn>();
    for var i in 0 ..< 200 do
      do
        var f: Fn := lambda() => i;
        q.Push(f);
        q.Push(f);
      end;
      t := t + q.Pop()() + q.Pop()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_double_store_9543,
           stack_push_of_one_function_local_twice_is_released_once_per_slot_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_stack_push_of_one_function_local_twice_is_released_once_per_slot), "39800\n");
}

// LinkedList<Fn>.AddLast: the same closure local is added twice and both nodes are removed. RED on base: LeakSanitizer (597 allocations over 200 iterations: the escaped local keeps its reference).
static const char* k_llist_add_last_of_one_function_local_twice_is_released_with_both_nodes = R"BZL(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var t := 0;
    var l := new LinkedList<Fn>();
    for var i in 0 ..< 200 do
      do
        var f: Fn := lambda() => i;
        l.AddLast(f);
        l.AddLast(f);
      end;
      t := t + l.First!() + l.Last!();
      l.RemoveFirst();
      l.RemoveFirst();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_double_store_9543,
           llist_add_last_of_one_function_local_twice_is_released_with_both_nodes_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_llist_add_last_of_one_function_local_twice_is_released_with_both_nodes), "39800\n");
}
