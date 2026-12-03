// FROZEN tests-first contract for #9543 (R44 campaign `uniform-plus-one`).
// Lane C - function value at Object: Array<Object> element, Object local, return at Object, and the
// Object-typed key/value/element of Dictionary and Set (S08, S12, S13, S15, S20, S21).
//
// STATUS: every row below is RED on r30-c1 BY DESIGN (milestone step 1, CLAUDE.md
// "Per-milestone workflow"). This file is NOT picked before gate 2; the R44 lane
// that pairs these sinks turns the rows GREEN without editing them (a row may only
// change for an explained test bug).
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: function-typed values are
// runtime-managed - "regardless of whether they capture" - and "carry no disposal
// obligation"; the runtime manages the closure object. So a function value stored
// into a container, box, record, choice or task result must stay callable for as
// long as the holder holds it, and the closure must be released exactly once when
// the holder lets go. §28.3.8 (v0.361) lists the function-typed holders. A store of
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

// S08: `Array<Object>.Add` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_arr_obj_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Array<Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Array<Object>, k: int)
    var h := new H(k);
    s.Add(h.cb);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Array<Object> := new Array<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S08: `Array<Object>.Add` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_arr_obj_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Array<Object>): int
    return (s[0] as Fn)!();
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Array<Object> := new Array<Object>();
      s.Add(lambda() => i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S20: `var o: Object := h.cb` (a borrowed function value boxed at Object, §3.1) returned to the caller. RED on base: heap-use-after-free. (The FRESH twin `var o: Object := lambda() => i` is CLEAN on base - review r43-rev-c120-9543-census - so it is a corpus candidate, not a row.)
static const char* k_object_local_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Mk(k: int): Object
    var h := new H(k);
    var o: Object := h.cb;
    return o;
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var o := Program.Mk(i);
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           object_local_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_object_local_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S21: a `return h.cb` / `return lambda` at declared return type `Object` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_obj_ret_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Mk(k: int): Object
    var h := new H(k);
    return h.cb;
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var o := Program.Mk(i);
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           obj_ret_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_obj_ret_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S21: a method declared `: Object` returns a FRESH lambda; the caller's `Object` local must release it. RED on base: LeakSanitizer (600 allocations).
static const char* k_object_return_fresh_function_value_is_released_by_the_caller = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Mk(k: int): Object
    return lambda() => k;
  end Mk;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var o := Program.Mk(i);
      t := t + (o as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           object_return_fresh_function_value_is_released_by_the_caller_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_object_return_fresh_function_value_is_released_by_the_caller), "19900\n");
}

// S12: `Dictionary<Object, int>.Add` with the function value as the KEY (boxed at Object, §3.1) stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_objkey_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<Object, int>): int
    var t := 0;
    for var e in s do t := t + (e.Key as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Dictionary<Object, int>, k: int)
    var h := new H(k);
    s.Add(h.cb, 0);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<Object, int> := new Dictionary<Object, int>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S12: `Dictionary<Object, int>.Add` with the function value as the KEY (boxed at Object, §3.1) stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_objkey_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<Object, int>): int
    var t := 0;
    for var e in s do t := t + (e.Key as Fn)!(); end for;
    return t;
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<Object, int> := new Dictionary<Object, int>();
      s.Add(lambda() => i, 0);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S13: the `Dictionary<int, Object>` indexer set with the function value as the VALUE (at Object, §3.1) stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_obj_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Dictionary<int, Object>, k: int)
    var h := new H(k);
    s[0] := h.cb;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S13: the `Dictionary<int, Object>` indexer set with the function value as the VALUE (at Object, §3.1) stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_obj_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[0] as Fn)!();
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      s[0] := lambda() => i;
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S15: `Set<Object>.Add` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_set_obj_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Set<Object>): int
    var t := 0;
    for var e in s do t := t + (e as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Set<Object>, k: int)
    var h := new H(k);
    s.Add(h.cb);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Set<Object> := new Set<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S15: `Set<Object>.Add` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_set_obj_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Set<Object>): int
    var t := 0;
    for var e in s do t := t + (e as Fn)!(); end for;
    return t;
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Set<Object> := new Set<Object>();
      s.Add(lambda() => i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S08 asymmetric arm: the `Array<Object>` INDEXER SET (`lowerCollectionIndexerSet`, a separate arm from Add) stores a BORROWED function value boxed at Object into an occupied slot. The slot must take its own reference. RED on base: heap-use-after-free.
static const char* k_arr_obj_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Array<Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Array<Object>, k: int)
    var h := new H(k);
    s.Add("seed");
    s[0] := h.cb;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Array<Object> := new Array<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S08 asymmetric arm: the `Array<Object>` indexer set stores a FRESH lambda boxed at Object; the container's teardown must release it. RED on base: LeakSanitizer (800 allocations over 200 iterations).
static const char* k_arr_obj_indexer_set_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Array<Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Array<Object>, k: int)
    s.Add("seed");
    s[0] := lambda() => k;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Array<Object> := new Array<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_indexer_set_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_indexer_set_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S08 give-back: an `Array<Object>` slot holding a function value is overwritten (`s[0] := other`); the slot must release the DISPLACED lambda. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_arr_obj_indexer_overwrite_releases_the_displaced_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Array<Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Array<Object>, k: int)
    s.Add(lambda() => k);
    s[0] := lambda() => k + 1;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Array<Object> := new Array<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_indexer_overwrite_releases_the_displaced_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_indexer_overwrite_releases_the_displaced_function_value), "20100\n");
}

// S08 give-back: `Array<Object>.RemoveAt` must release the removed slot's function value; the survivor is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_arr_obj_remove_at_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Array<Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Array<Object>, k: int)
    s.Add(lambda() => k);
    s.Add(lambda() => k + 1);
    s.RemoveAt(0);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Array<Object> := new Array<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_remove_at_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_remove_at_releases_the_removed_function_value), "20100\n");
}

// S08 give-back: `Array<Object>.Clear` must release every stored function value. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_arr_obj_clear_releases_every_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Array<Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Array<Object>, k: int)
    s.Add(lambda() => k);
    s.Clear();
    s.Add(lambda() => k);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Array<Object> := new Array<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_clear_releases_every_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_clear_releases_every_function_value), "19900\n");
}

// S13 asymmetric arm: `Dictionary<int, Object>.Add` (the census row used the indexer set) stores a BORROWED function value boxed at Object. The dictionary must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_obj_add_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Dictionary<int, Object>, k: int)
    var h := new H(k);
    s.Add(0, h.cb);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_add_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_add_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S13 asymmetric arm: `Dictionary<int, Object>.Add` stores a FRESH lambda boxed at Object; the container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_obj_add_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Dictionary<int, Object>, k: int)
    s.Add(0, lambda() => k);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_add_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_add_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S13 asymmetric arm: `Dictionary<int, Object>.TryAdd` stores a BORROWED function value boxed at Object. RED on base: heap-use-after-free.
static const char* k_dict_obj_try_add_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Dictionary<int, Object>, k: int)
    var h := new H(k);
    if s.TryAdd(0, h.cb) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_try_add_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_try_add_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S13 asymmetric arm: `Dictionary<int, Object>.TryAdd` stores a FRESH lambda boxed at Object. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_obj_try_add_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Dictionary<int, Object>, k: int)
    if s.TryAdd(0, lambda() => k) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_try_add_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_try_add_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S13 give-back: `Dictionary<int, Object>` indexer set over an occupied key must release the DISPLACED function value boxed at Object. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_dict_obj_indexer_overwrite_releases_the_displaced_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[0] as Fn)!();
  end Read;
  static method Fill(s: Dictionary<int, Object>, k: int)
    s.Add(0, lambda() => k);
    s[0] := lambda() => k + 1;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_indexer_overwrite_releases_the_displaced_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_indexer_overwrite_releases_the_displaced_function_value), "20100\n");
}

// S13 give-back: `Dictionary<int, Object>.Remove` must release the removed value's function value boxed at Object. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_dict_obj_remove_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Object>): int
    return (s[1] as Fn)!();
  end Read;
  static method Fill(s: Dictionary<int, Object>, k: int)
    s.Add(0, lambda() => k);
    s.Add(1, lambda() => k + 1);
    if s.Remove(0) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Object> := new Dictionary<int, Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_remove_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_remove_releases_the_removed_function_value), "20100\n");
}

// S12 asymmetric arm: the `Dictionary<Object, int>` INDEXER SET with a BORROWED function value as the KEY (boxed at Object, §3.1). The dictionary must take its own reference to the key. RED on base: heap-use-after-free.
static const char* k_dict_objkey_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<Object, int>): int
    var t := 0;
    for var e in s do t := t + (e.Key as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Dictionary<Object, int>, k: int)
    var h := new H(k);
    s[h.cb] := 0;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<Object, int> := new Dictionary<Object, int>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S12 asymmetric arm: the `Dictionary<Object, int>` indexer set with a FRESH lambda as the KEY; teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_objkey_indexer_set_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<Object, int>): int
    var t := 0;
    for var e in s do t := t + (e.Key as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Dictionary<Object, int>, k: int)
    s[lambda() => k] := 0;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<Object, int> := new Dictionary<Object, int>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_indexer_set_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_indexer_set_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S12 asymmetric arm: `Dictionary<Object, int>.TryAdd` with a BORROWED function value as the KEY. RED on base: heap-use-after-free.
static const char* k_dict_objkey_try_add_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<Object, int>): int
    var t := 0;
    for var e in s do t := t + (e.Key as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Dictionary<Object, int>, k: int)
    var h := new H(k);
    if s.TryAdd(h.cb, 0) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<Object, int> := new Dictionary<Object, int>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_try_add_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_try_add_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S12 asymmetric arm: `Dictionary<Object, int>.TryAdd` with a FRESH lambda as the KEY. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_objkey_try_add_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<Object, int>): int
    var t := 0;
    for var e in s do t := t + (e.Key as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Dictionary<Object, int>, k: int)
    if s.TryAdd(lambda() => k, 0) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<Object, int> := new Dictionary<Object, int>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_try_add_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_try_add_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S12 give-back: `Dictionary<Object, int>.Remove` must release the removed KEY's function value (boxed at Object); the survivor is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_dict_objkey_remove_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<Object, int>): int
    var t := 0;
    for var e in s do t := t + (e.Key as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Dictionary<Object, int>, k: int)
    var a: Fn := lambda() => k;
    s.Add(a, 0);
    s.Add(lambda() => k + 1, 1);
    if s.Remove(a) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<Object, int> := new Dictionary<Object, int>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_remove_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_remove_releases_the_removed_function_value), "20100\n");
}

// S15 asymmetric arm: `Set<Object>.TryAdd` stores a BORROWED function value boxed at Object. RED on base: heap-use-after-free.
static const char* k_set_obj_try_add_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Set<Object>): int
    var t := 0;
    for var e in s do t := t + (e as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Set<Object>, k: int)
    var h := new H(k);
    if s.TryAdd(h.cb) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Set<Object> := new Set<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_try_add_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_try_add_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S15 asymmetric arm: `Set<Object>.TryAdd` stores a FRESH lambda boxed at Object. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_set_obj_try_add_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Set<Object>): int
    var t := 0;
    for var e in s do t := t + (e as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Set<Object>, k: int)
    if s.TryAdd(lambda() => k) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Set<Object> := new Set<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_try_add_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_try_add_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S15 give-back: `Set<Object>.Remove` must release the removed element's function value (boxed at Object); the survivor is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_set_obj_remove_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Set<Object>): int
    var t := 0;
    for var e in s do t := t + (e as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Set<Object>, k: int)
    var a: Fn := lambda() => k;
    s.Add(a);
    s.Add(lambda() => k + 1);
    if s.Remove(a) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Set<Object> := new Set<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_remove_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_remove_releases_the_removed_function_value), "20100\n");
}

// S15 give-back: `Set<Object>.Clear` must release every stored element's function value. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_set_obj_clear_releases_every_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Set<Object>): int
    var t := 0;
    for var e in s do t := t + (e as Fn)!(); end for;
    return t;
  end Read;
  static method Fill(s: Set<Object>, k: int)
    s.Add(lambda() => k);
    s.Clear();
    s.Add(lambda() => k);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Set<Object> := new Set<Object>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_clear_releases_every_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_clear_releases_every_function_value), "19900\n");
}

// S15 asymmetric arm: a `Set<Object>` literal `[v]` returned from a method (`materializeHeapSetLiteral`, a separate insert arm from Add/TryAdd) stores a BORROWED function value (the field of a holder `h` that dies at the end of `Make`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_set_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Set<Object>
    var h := new H(k);
    return [h.cb];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      for var e in s do t := t + (e as Fn)!(); end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S15 asymmetric arm: a `Set<Object>` literal `[v]` returned from a method (`materializeHeapSetLiteral`, a separate insert arm from Add/TryAdd) stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_set_obj_literal_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Set<Object>
    return [lambda() => k];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      for var e in s do t := t + (e as Fn)!(); end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           set_obj_literal_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_set_obj_literal_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S08 asymmetric arm: a `Array<Object>` literal `[v]` returned from a method (`materializeHeapCollectionLiteral`, a separate insert arm from Add) stores a BORROWED function value (the field of a holder `h` that dies at the end of `Make`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_arr_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Array<Object>
    var h := new H(k);
    return [h.cb];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      t := t + (s[0] as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S08 asymmetric arm: a `Array<Object>` literal `[v]` returned from a method (`materializeHeapCollectionLiteral`, a separate insert arm from Add) stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_arr_obj_literal_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Array<Object>
    return [lambda() => k];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      t := t + (s[0] as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           arr_obj_literal_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_arr_obj_literal_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S13 asymmetric arm: a `Dictionary<int, Object>` literal `[0: v]` returned from a method (`materializeHeapDictLiteral`) stores a BORROWED function value (the field of a holder `h` that dies at the end of `Make`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Dictionary<int, Object>
    var h := new H(k);
    return [0: h.cb];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      t := t + (s[0] as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_literal_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S13 asymmetric arm: a `Dictionary<int, Object>` literal `[0: v]` returned from a method (`materializeHeapDictLiteral`) stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_obj_literal_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Dictionary<int, Object>
    return [0: lambda() => k];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      t := t + (s[0] as Fn)!();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_obj_literal_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_obj_literal_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S12 asymmetric arm: a `Dictionary<Object, int>` literal `[v: 0]` returned from a method, the function value is the KEY (`materializeHeapDictLiteral`) stores a BORROWED function value (the field of a holder `h` that dies at the end of `Make`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_objkey_literal_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Dictionary<Object, int>
    var h := new H(k);
    return [h.cb: 0];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      for var e in s do t := t + (e.Key as Fn)!(); end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_literal_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_literal_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S12 asymmetric arm: a `Dictionary<Object, int>` literal `[v: 0]` returned from a method, the function value is the KEY (`materializeHeapDictLiteral`) stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_objkey_literal_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Make(k: int): owned Dictionary<Object, int>
    return [lambda() => k: 0];
  end Make;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s := Program.Make(i);
      for var e in s do t := t + (e.Key as Fn)!(); end for;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_object_box_return_9543,
           dict_objkey_literal_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_objkey_literal_fresh_function_value_is_released_with_the_container), "19900\n");
}
