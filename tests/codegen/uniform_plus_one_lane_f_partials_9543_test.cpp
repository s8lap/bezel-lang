// FROZEN tests-first contract for #9543 (R44 campaign `uniform-plus-one`).
// Lane F - PARTIAL sinks: FrozenArray copy, `ref` field store, lazy selector over a local function value (S06, S36, S37).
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

// S06: `FrozenArray<Fn>.From(a)` copies the shell and retains the elements; the frozen value's teardown must free the copy shell and release the elements. RED on base: LeakSanitizer (1000 allocations).
static const char* k_frozen_array_of_function_values_releases_its_copy = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Mk(k: int): FrozenArray<Fn>
    var a := new Array<Fn>();
    a.Add(lambda() => k);
    return FrozenArray<Fn>.From(a);
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var a := Program.Mk(i);
      t := t + a[0]();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_f_partials_9543,
           frozen_array_of_function_values_releases_its_copy_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_frozen_array_of_function_values_releases_its_copy), "19900\n");
}

// S36: `PutP(ref c.f, i)` with callee `slot := lambda() => k` overwrites the field's constructor-time closure; the displaced closure and the new one must each be released once. RED on base: LeakSanitizer (400 allocations). (The BORROWED twin `Put(ref c.f, h)` is CLEAN on base - the 9249 caller-side transfer - so it is a corpus candidate.)
static const char* k_ref_param_store_of_fresh_lambda_into_a_class_field_releases_the_displaced_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
class C
  public f: Fn;
  public constructor() this.f := lambda() => 0; end constructor;
end C;
public class Program
  static method PutP(ref slot: Fn, k: int)
    slot := lambda() => k;
  end PutP;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var c := new C();
      Program.PutP(ref c.f, i);
      t := t + c.f();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_f_partials_9543,
           ref_param_store_of_fresh_lambda_into_a_class_field_releases_the_displaced_value_spec_22_3_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_ref_param_store_of_fresh_lambda_into_a_class_field_releases_the_displaced_value), "19900\n");
}

// S37: `xs.Where(lambda(x) => x < f()).ToArray()` where `f` is a captured function-typed local; the lazy sequence's selector closure must be released with the sequence. Expected output: sum over i of |{x in [1,2,3] : x < i+1}|. RED on base: LeakSanitizer (200 allocations).
static const char* k_lazy_where_over_captured_function_local_releases_the_selector = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Q(xs: Array<int>, k: int): owned Array<int>
    var h := new H(k);
    var f := h.cb;
    return xs.Where(lambda(x: int) => x < f()).ToArray();
  end Q;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [1, 2, 3];
      t := t + Program.Q(xs, i).Count;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_f_partials_9543,
           lazy_where_over_captured_function_local_releases_the_selector_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_lazy_where_over_captured_function_local_releases_the_selector), "594\n");
}

// S37: `var p := lambda(x: int) => x < f(); xs.Where(p).ToArray()`: the selector is a LOCAL function value, so the lazy sequence's own-flag (set only for inline lambdas on base) is not set. RED on base: LeakSanitizer (1200 allocations).
static const char* k_lazy_where_over_function_local_selector_releases_the_selector = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Q(xs: Array<int>, k: int): owned Array<int>
    var h := new H(k);
    var f := h.cb;
    var p := lambda(x: int) => x < f();
    return xs.Where(p).ToArray();
  end Q;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var xs: Array<int> := [1, 2, 3];
      t := t + Program.Q(xs, i).Count;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_f_partials_9543,
           lazy_where_over_function_local_selector_releases_the_selector_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_lazy_where_over_function_local_selector_releases_the_selector), "594\n");
}
