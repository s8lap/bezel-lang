// FROZEN tests-first contract for #9543 (R44 campaign `uniform-plus-one`).
// Lane B - Queue / Stack / LinkedList sinks (S16-S18).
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

// S16: `Queue<Fn>.Enqueue` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_queue_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Queue<Fn>): int
    var t := 0;
    for var e in s do t := t + e(); end for;
    return t;
  end Read;
  static method Fill(s: Queue<Fn>, k: int)
    var h := new H(k);
    s.Enqueue(h.cb);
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

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           queue_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_queue_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S16: `Queue<Fn>.Enqueue` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_queue_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Queue<Fn>): int
    var t := 0;
    for var e in s do t := t + e(); end for;
    return t;
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Queue<Fn> := new Queue<Fn>();
      s.Enqueue(lambda() => i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           queue_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_queue_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S17: `Stack<Fn>.Push` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_stack_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Stack<Fn>): int
    var t := 0;
    for var e in s do t := t + e(); end for;
    return t;
  end Read;
  static method Fill(s: Stack<Fn>, k: int)
    var h := new H(k);
    s.Push(h.cb);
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

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           stack_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_stack_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S17: `Stack<Fn>.Push` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_stack_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Stack<Fn>): int
    var t := 0;
    for var e in s do t := t + e(); end for;
    return t;
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Stack<Fn> := new Stack<Fn>();
      s.Push(lambda() => i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           stack_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_stack_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S18: `LinkedList<Fn>.AddLast` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_llist_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: LinkedList<Fn>): int
    return s.First!();
  end Read;
  static method Fill(s: LinkedList<Fn>, k: int)
    var h := new H(k);
    s.AddLast(h.cb);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: LinkedList<Fn> := new LinkedList<Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           llist_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_llist_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S18: `LinkedList<Fn>.AddLast` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_llist_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: LinkedList<Fn>): int
    return s.First!();
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: LinkedList<Fn> := new LinkedList<Fn>();
      s.AddLast(lambda() => i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           llist_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_llist_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S16 give-back: `Queue<Fn>.Dequeue` hands the slot's reference to the caller's local, which releases it at scope end; the remaining element is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_queue_dequeue_gives_the_function_value_back_to_the_caller = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Queue<Fn>): int
    var f := s.Dequeue();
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

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           queue_dequeue_gives_the_function_value_back_to_the_caller_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_queue_dequeue_gives_the_function_value_back_to_the_caller), "40000\n");
}

// S16 give-back: `Queue<Fn>.Clear` must release every stored function value. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_queue_clear_releases_every_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Queue<Fn>): int
    return s.Peek()();
  end Read;
  static method Fill(s: Queue<Fn>, k: int)
    s.Enqueue(lambda() => k);
    s.Clear();
    s.Enqueue(lambda() => k);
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

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           queue_clear_releases_every_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_queue_clear_releases_every_function_value), "19900\n");
}

// S17 give-back: `Stack<Fn>.Pop` hands the slot's reference to the caller's local, which releases it at scope end; the remaining element is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_stack_pop_gives_the_function_value_back_to_the_caller = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Stack<Fn>): int
    var f := s.Pop();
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

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           stack_pop_gives_the_function_value_back_to_the_caller_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_stack_pop_gives_the_function_value_back_to_the_caller), "40000\n");
}

// S17 give-back: `Stack<Fn>.Clear` must release every stored function value. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_stack_clear_releases_every_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Stack<Fn>): int
    return s.Peek()();
  end Read;
  static method Fill(s: Stack<Fn>, k: int)
    s.Push(lambda() => k);
    s.Clear();
    s.Push(lambda() => k);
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

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           stack_clear_releases_every_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_stack_clear_releases_every_function_value), "19900\n");
}

// S18 give-back: `LinkedList<Fn>.RemoveFirst` must release the removed node's function value; the survivor is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_llist_remove_first_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: LinkedList<Fn>): int
    return s.First!();
  end Read;
  static method Fill(s: LinkedList<Fn>, k: int)
    s.AddLast(lambda() => k);
    s.AddLast(lambda() => k + 1);
    s.RemoveFirst();
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: LinkedList<Fn> := new LinkedList<Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           llist_remove_first_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_llist_remove_first_releases_the_removed_function_value), "20100\n");
}

// S18 give-back: `LinkedList<Fn>.RemoveLast` must release the removed node's function value. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_llist_remove_last_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: LinkedList<Fn>): int
    return s.First!();
  end Read;
  static method Fill(s: LinkedList<Fn>, k: int)
    s.AddLast(lambda() => k);
    s.AddLast(lambda() => k + 1);
    s.RemoveLast();
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: LinkedList<Fn> := new LinkedList<Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           llist_remove_last_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_llist_remove_last_releases_the_removed_function_value), "19900\n");
}

// S18 asymmetric arm: `LinkedList<Fn>.AddFirst` (a separate arm from AddLast) stores a BORROWED function value. The list must take its own reference. RED on base: heap-use-after-free.
static const char* k_llist_add_first_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: LinkedList<Fn>): int
    return s.First!();
  end Read;
  static method Fill(s: LinkedList<Fn>, k: int)
    var h := new H(k);
    s.AddFirst(h.cb);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: LinkedList<Fn> := new LinkedList<Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           llist_add_first_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_llist_add_first_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S18 asymmetric arm: `LinkedList<Fn>.AddFirst` stores a FRESH lambda; the container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_llist_add_first_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: LinkedList<Fn>): int
    return s.First!();
  end Read;
  static method Fill(s: LinkedList<Fn>, k: int)
    s.AddFirst(lambda() => k);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: LinkedList<Fn> := new LinkedList<Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_b_queue_stack_linkedlist_9543,
           llist_add_first_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_llist_add_first_fresh_function_value_is_released_with_the_container), "19900\n");
}
