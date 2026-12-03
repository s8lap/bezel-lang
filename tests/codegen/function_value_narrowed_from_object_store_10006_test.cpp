// #10006: a function value NARROWED FROM `Object` carries the empty source set,
// whatever the spelling of the narrowing.
//
// THE RULE. §28.3 *Provenance* clause 5 (v0.361): "A function value read from a
// field, a collection, a property or an indexer, or narrowed from `Object`, or
// from a value whose type is a bare type parameter, by an `as` or a typed-pattern
// binding (§17.4, §19.3), carries the empty set". §28.9 (v0.361): function values
// are runtime-managed and "carry no disposal obligation". So the function value an
// awaiter narrows out of a `Task<Object>` result is not a borrow of the task: it
// may be stored where it outlives the task, and the store must keep it callable.
//
// THE BUG. Sema followed the `Object` holder's task source through the cast, so
// the DIRECT spelling `q.Enqueue((o as Fn)!)` was rejected under §28.11's
// borrowing-collection store rule while the same store through a local
// (`var g := o as Fn; q.Enqueue(g!)`) was admitted.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations: the
// task is disposed at the end of the inner block, the queue hands the value back
// afterwards and it is invoked. sum of k, k = 0..199 = 19900.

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

// The issue's first line: the direct spelling. RED before the fix: rejected at
// compile time.
BEZEL_TEST(function_value_narrowed_from_object_store_10006,
           direct_as_cast_of_a_task_object_result_is_stored_in_a_queue_spec_28_3_provenance_clause_5_v0_361) {
    BEZEL_EXPECT_EQ(runOut(program("        q.Enqueue((o as Fn)!);\n")), "19900\n");
}

// #10006 fix-forward (§28.9 / §28.11 / §30.5, v0.361): the same store into a
// stamped `Stack<F>` (#9543 lane B). The slot takes a reference of its own,
// so the reader's reference to the `Task<Object>` result must be released at
// `o`'s scope end. RED before the fix-forward: the reader DISOWNED the task's
// reference and nothing released it (LSan: 15200 B / 600 allocations; the
// output is right). A fix keyed on `Enqueue` alone leaves this row red.
BEZEL_TEST(function_value_narrowed_from_object_store_10006,
           direct_as_cast_of_a_task_object_result_is_pushed_on_a_stack_spec_28_9_spec_30_5_v0_361) {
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
        s.Push((o as Fn)!);
      end;
      t := t + s.Pop()();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
    BEZEL_EXPECT_EQ(runOut(prog), "19900\n");
}
