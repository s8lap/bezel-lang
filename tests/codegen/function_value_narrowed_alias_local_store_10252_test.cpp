// #10252: an `await`ed `Task<Object>` fn value stored into a stamped
// Queue/Stack through an ALIAS local (`var g := o as Fn; q.Enqueue(g!)`)
// leaks the closure and its env.
//
// THE RULE. §28.9 (v0.361): a function value is runtime-managed — "the
// heap-allocated closure object that backs it" — so every reference to it is
// released exactly once, whoever holds it. §28.11 (v0.361): a store into a
// collection slot that takes a reference of its own keeps that reference
// ("store: stores the reference"). §30.5 (v0.361) Pattern A: every awaiter
// receives a borrow of the task's result, and the task keeps a reference of
// its own; the reader never lives on the task's reference.
//
// THE BUG. The #10006 fix-forward (r30-c1's 7e4d80478) made the SHARING
// read — `var o := await tk` takes a reference of its own and releases it at
// `o`'s scope end — admit the DIRECT spelling `q.Enqueue((o as Fn)!)`: the
// narrowing is itself the sink-store argument, so the walk reads it as a
// store that keeps nothing, and the store's hand-off re-counts the slot's
// reference (`bz_seq_fnval_relieved`) while the reader holds its own. The
// ALIAS spelling binds the reader's value into a local FIRST
// (`var g := o as Fn;`), so the narrowing was read as an ordinary use: the
// reader kept the DISOWNING read, the task's reference was handed to it and
// never released, and the stamped slot's own reference did not balance it.
// MEASURED on r30-c1 (c97ea1e3a): the issue's program prints 19900 and
// leaks 15200 byte(s) in 600 allocation(s) (LSan), the closure and its env.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations:
// the task is disposed at the end of the inner block, the queue hands the
// value back afterwards and it is invoked. sum of k, k = 0..199 = 19900. A
// leak fails the row (the harness reads the sanitizer report, never the exit
// code).

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The issue's program: the ALIAS spelling. `store` is the line that stores
// the narrowed value.
std::string program(const std::string& store) {
    return R"BZL(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    var q := new Queue<Fn>();
    for var i in 0 ..< 200 do
      do
        using var tk := Program.A(i);
        var o := await tk;
)BZL" + store + R"BZL(
      end;
      t := t + q.Dequeue()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
}

}  // namespace

// The issue's own repro: the alias local stored into a stamped `Queue<Fn>`.
// RED before the fix: the reader DISOWNED the task's reference and nothing
// released it (LSan: 15200 B / 600 allocations; the output is right).
BEZEL_TEST(function_value_narrowed_alias_local_store_10252,
           alias_local_as_cast_of_a_task_object_result_is_stored_in_a_queue_spec_28_9_spec_28_11_v0_361) {
    auto r = runAotChecked(program("        var g := o as Fn; q.Enqueue(g!);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
}

// The same store into a stamped `Stack<F>` (§30.5's stamped element slot).
// RED before the fix, for the same reason; a fix keyed on `Enqueue` alone
// leaves this row red.
BEZEL_TEST(function_value_narrowed_alias_local_store_10252,
           alias_local_as_cast_of_a_task_object_result_is_pushed_on_a_stack_spec_28_9_spec_28_11_v0_361) {
    const std::string prog = R"BZL(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class Program
  static async method A(k: int): Task<Object>
    return lambda() => k;
  end A;
  public static async method Main(): Task<int>
    var t := 0;
    var s := new Stack<Fn>();
    for var i in 0 ..< 200 do
      do
        using var tk := Program.A(i);
        var o := await tk;
        var g := o as Fn; s.Push(g!);
      end;
      t := t + s.Pop()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    auto r = runAotChecked(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "19900\n");
}
