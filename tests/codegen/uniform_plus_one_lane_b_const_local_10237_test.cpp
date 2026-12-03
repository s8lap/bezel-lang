// #10237 (R44 campaign `uniform-plus-one`), lane B twin for runtime `const` locals.
//
// THE RULE. §21.1 (v0.361): a runtime `const` binds a value-typed expression like
// a `var` does, and §28.9 (v0.361), *Runtime-managed types*: a function value is
// released exactly once by its last holder. Lane B's `Dequeue()` / `Pop()` bind
// (`var f := s.Dequeue();`) hands the slot's reference to the caller's local; the
// `const` spelling of the same bind must do the same. On r30-c1 the move-out scan
// (`seqMoveOutScan`) read `LocalDecl` only, so `const f := s.Dequeue();` leaked.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LSan), 200 iterations so a
// leak fires; the sum is fixed by the program: sum over i of (i + i + 1) = 40000.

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

// const twin of lane B's `Dequeue` give-back row: `const f := s.Dequeue();` hands the slot's reference to the const local, which releases it at scope end. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_const_queue_dequeue = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Read(s: Queue<Fn>): int
    const f := s.Dequeue();
    return f() + s.Peek()();
  end Read;
  static method Fill(s: Queue<Fn>, k: int)
    s.Enqueue(lambda() => k);
    s.Enqueue(lambda() => k + 1);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Queue<Fn> := new Queue<Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_const_local_10237,
           const_local_queue_dequeue_gives_the_function_value_back_spec_21_1_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_const_queue_dequeue), "40000\n");
}

// const twin of lane B's `Pop` give-back row: `const f := s.Pop();` hands the slot's reference to the const local, which releases it at scope end. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_const_stack_pop = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Read(s: Stack<Fn>): int
    const f := s.Pop();
    return f() + s.Peek()();
  end Read;
  static method Fill(s: Stack<Fn>, k: int)
    s.Push(lambda() => k);
    s.Push(lambda() => k + 1);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Stack<Fn> := new Stack<Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_const_local_10237,
           const_local_stack_pop_gives_the_function_value_back_spec_21_1_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_const_stack_pop), "40000\n");
}
