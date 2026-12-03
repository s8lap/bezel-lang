// FROZEN tests-first contract for #9543 (R44 campaign `uniform-plus-one`).
// Lane E - record construction / frame crossing / `with`, choice payload (S31-S34).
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

// S31: `return new R(h.cb)` stores a BORROWED function value in a record component (a function-typed holder, §28.3.8). RED on base: heap-use-after-free. (The FRESH twin `new R(lambda)` constructed and read in the same frame is CLEAN on base, so it is not a row.)
static const char* k_record_construction_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn);
public class Program
  static method Mk(k: int): R
    var h := new H(k);
    return new R(h.cb);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           record_construction_borrowed_function_value_stays_callable_after_its_holder_dies_spec_9_7_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_record_construction_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S32: `return new R(lambda() => k)`: a record holding a fresh function value crosses a frame; the caller's record local must release it. RED on base: LeakSanitizer (600 allocations).
static const char* k_record_returned_from_method_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn);
public class Program
  static method Mk(k: int): R
    return new R(lambda() => k);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           record_returned_from_method_fresh_function_value_is_released_spec_9_7_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_record_returned_from_method_fresh_function_value_is_released), "19900\n");
}

// S32: `var r := new R(lambda); return r;`. RED on base: LeakSanitizer (600 allocations).
static const char* k_record_local_returned_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn);
public class Program
  static method Mk(k: int): R
    var r := new R(lambda() => k);
    return r;
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           record_local_returned_fresh_function_value_is_released_spec_9_7_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_record_local_returned_fresh_function_value_is_released), "19900\n");
}

// S32: `var r := new R(lambda); var r2 := r; return r2;` (a record copy shares the closure; one reference per holder). RED on base: LeakSanitizer (600 allocations).
static const char* k_record_local_copied_then_returned_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn);
public class Program
  static method Mk(k: int): R
    var r := new R(lambda() => k);
    var r2 := r;
    return r2;
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           record_local_copied_then_returned_fresh_function_value_is_released_spec_9_7_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_record_local_copied_then_returned_fresh_function_value_is_released), "19900\n");
}

// S33: `r with (f := h.cb)` stores a BORROWED function value. RED on base: heap-use-after-free.
static const char* k_record_with_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn, n: int);
public class Program
  static method Mk(k: int): R
    var h := new H(k);
    var r := new R(lambda() => 0, 1);
    return r with (f := h.cb);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           record_with_borrowed_function_value_stays_callable_after_its_holder_dies_spec_9_7_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_record_with_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S33: `r with (f := lambda() => k)` returned from a method. RED on base: LeakSanitizer (800 allocations).
static const char* k_record_with_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
record R(f: Fn, n: int);
public class Program
  static method Mk(k: int): R
    var r := new R(lambda() => 0, 1);
    return r with (f := lambda() => k);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var r := Program.Mk(i);
      t := t + r.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           record_with_fresh_function_value_is_released_spec_9_7_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_record_with_fresh_function_value_is_released), "19900\n");
}

// S34: `Ch.A(h.cb)` stores a BORROWED function value in a choice payload (§28.3.8 lists a choice case's payload field as a function-typed holder). RED on base: heap-use-after-free.
static const char* k_choice_payload_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
choice Ch A(f: Fn), B; end Ch;
public class Program
  static method Mk(k: int): Ch
    var h := new H(k);
    return Ch.A(h.cb);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var c := Program.Mk(i);
      case c of
        A(var f) => t := t + f();,
        B => t := t + 0;
      end case;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           choice_payload_borrowed_function_value_stays_callable_after_its_holder_dies_spec_35_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_choice_payload_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S34: `Ch.A(lambda() => i)` matched with `case`. RED on base: LeakSanitizer (597 allocations).
static const char* k_choice_payload_fresh_function_value_is_released = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
choice Ch A(f: Fn), B; end Ch;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var c := Ch.A(lambda() => i);
      case c of
        A(var f) => t := t + f();,
        B => t := t + 0;
      end case;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_e_record_with_choice_9543,
           choice_payload_fresh_function_value_is_released_spec_35_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_choice_payload_fresh_function_value_is_released), "19900\n");
}
