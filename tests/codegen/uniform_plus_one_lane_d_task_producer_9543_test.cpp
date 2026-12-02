// #9543 lane D (R44 campaign `uniform-plus-one`): the PRODUCER of a
// `Task<Object>` result that holds a function value.
//
// THE RULE. §30.5 (v0.361), Pattern A: "the task owns any class-typed result it
// produces"; §28.9: function values are runtime-managed and "carry no disposal
// obligation". So a function value an `async` body returns as `Object` must
// stay callable for the awaiter although the holder the body read it from is
// gone, and the closure must be released exactly once.
//
// WHAT EACH ROW PINS. The result holds a reference of its own to the function
// value wherever the value is alive BY CONSTRUCTION at the `return` (a counted
// field's own read; a local that took its reference at the bind), and nowhere
// else:
//   * rows 1, 2 and 3 are RED on r30-c1 by a USE-AFTER-FREE (the result
//     borrowed a reference the holder released before the task was read);
//   * row 4 is RED on r30-c1 by a LEAK (the function-typed edge's reference
//     was never released), and RED by a LEAK under a fix that takes at the
//     `return` and forgets the edge that unwinds before the task completes;
//   * rows 5 and 6 are the two boundary controls, GREEN on r30-c1. Row 5 is
//     RED by a LEAK under a fix whose give-back a read disowns (the result's
//     new reference is never released: LeakSanitizer, 200 closures). Row 6 is
//     RED by a USE-AFTER-FREE under a fix that retains at the `return`
//     whatever the operand holds (an `Object` local can hold a value nothing
//     keeps any more; retaining it and releasing it at teardown frees it
//     twice).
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

std::string program(const std::string& members, const std::string& loop) {
    return R"BZL(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
)BZL" + members + R"BZL(
  public static async method Main(): Task<int>
    var t := 0;
)BZL" + loop + R"BZL(
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";
}

const char* kReaderCalls = R"BZL(
    for var i in 0 ..< 200 do
      using var tk := Program.AX(i);
      var o := await tk;
      t := t + (o as Fn)!();
    end for;
)BZL";

}  // namespace

// The holder is disposed explicitly between the bind and the `return`. The
// local took its reference at the bind. sum of k + 1, k = 0..199 = 20100.
BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_producer_9543,
           holder_disposed_between_the_bind_and_the_return_keeps_the_result_callable_spec_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(program(R"BZL(
  static async method AX(k: int): Task<Object>
    var h := new H(k);
    var o: Object := h.cb;
    h.Dispose();
    return o;
  end AX;
)BZL", kReaderCalls)), "20100\n");
}

// The operand is the field read itself; the holder dies on the return edge.
BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_producer_9543,
           field_read_returned_as_object_outlives_its_holder_spec_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(program(R"BZL(
  static async method AX(k: int): Task<Object>
    var h := new H(k);
    return h.cb as Object;
  end AX;
)BZL", kReaderCalls)), "20100\n");
}

// The local is narrowed back to its function type at the `return`, after the
// holder was disposed: the reference the `return` edge mints for a function-
// typed operand is a real one (the local kept the value alive), and the task
// gives it back.
BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_producer_9543,
           local_narrowed_back_to_its_function_type_after_the_holder_is_disposed_spec_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(program(R"BZL(
  static async method AX(k: int): Task<Object>
    var h := new H(k);
    var o: Object := h.cb;
    h.Dispose();
    return (o as Fn)!;
  end AX;
)BZL", kReaderCalls)), "20100\n");
}

// A cleanup on the `return` edge throws (a destructor, on every even `k`), so
// the result is never delivered: the reference the edge took for it (one edge
// per shape: the counted field's read, the edge's mint for a function-typed
// operand, the local that took its reference at the bind) is dropped on the
// unwind edge (§28.3 *Exception-path discharge*). 100 faulted awaits count 1
// each; the odd `k` sum k + 1 = 10100.
BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_producer_9543,
           cleanup_that_throws_on_the_return_edge_drops_the_reference_the_edge_took_spec_28_3_30_5_v0_361) {
    BEZEL_EXPECT_EQ(runOut(R"BZL(
module M;
import System;
import System.Collections;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class D
  public n: int;
  public constructor(n: int) this.n := n; end constructor;
  destructor
    if this.n mod 2 = 0 then throw new InvalidOperationException("x"); end if;
  end destructor;
end D;
public class Program
  static async method AX(h: H, k: int): Task<Object>
    var d := new D(k);
    if k mod 3 = 0 then
      return h.cb as Object;
    elif k mod 3 = 1 then
      return h.cb;
    end if;
    var o: Object := h.cb;
    return o;
  end AX;
  public static async method Main(): Task<int>
    var t := 0;
    var hs := new OwningArray<H>();
    for var i in 0 ..< 200 do
      hs.Add(new H(i));
    end for;
    for var i in 0 ..< 200 do
      using var tk := Program.AX(hs[i], i);
      try
        var o := await tk;
        t := t + (o as Fn)!();
      catch
        InvalidOperationException => do t := t + 1; end
      end try;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL"), "10200\n");
}

// CONTROL (green on r30-c1). The holder outlives the task, and the reader
// keeps the value past the task's teardown: the reference the result added is
// given back whatever the reader did with the pointer, and the holder's own
// keeps the value callable.
BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_producer_9543,
           control_value_kept_past_the_task_lives_on_its_holder_and_nothing_leaks_spec_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(program(R"BZL(
  static async method AX(h: H): Task<Object>
    var o: Object := h.cb;
    return o;
  end AX;
)BZL", R"BZL(
    var q := new Queue<Fn>();
    var hs := new OwningArray<H>();
    for var i in 0 ..< 200 do
      hs.Add(new H(i));
    end for;
    for var i in 0 ..< 200 do
      using var tk := Program.AX(hs[i]);
      var o := await tk;
      var g := o as Fn;
      q.Enqueue(g!);
    end for;
    while q.Count > 0 do
      var g := q.Dequeue();
      t := t + g();
    end while;
)BZL")), "20100\n");
}

// CONTROL (green on r30-c1). An `Object` local whose value nothing keeps any
// more (it was read from a holder a callee already disposed) is returned and
// never read: no reference can be taken to it.
BEZEL_TEST(codegen_uniform_plus_one_lane_d_task_producer_9543,
           control_object_local_that_outlived_its_holder_is_returned_untouched_spec_30_5_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(program(R"BZL(
  static method Mk(k: int): Object
    var h := new H(k);
    var o: Object := h.cb;
    return o;
  end Mk;
  static async method AX(k: int): Task<Object>
    var o := Program.Mk(k);
    return o;
  end AX;
)BZL", R"BZL(
    for var i in 0 ..< 200 do
      using var tk := Program.AX(i);
      await tk;
      t := t + 1;
    end for;
)BZL")), "200\n");
}
