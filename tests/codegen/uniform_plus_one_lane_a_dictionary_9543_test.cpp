// FROZEN tests-first contract for #9543 (R44 campaign `uniform-plus-one`).
// Lane A - Dictionary / SortedDictionary / catch-guard sinks (sinks S09-S11, S35). The Object-typed
// rows (S12, S13, S15: the box leg belongs to lane C, `boxForTarget`) moved to lane C in R44 (c02).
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

// S09: `Dictionary<int, Fn>.Add` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_add_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: Dictionary<int, Fn>, k: int)
    var h := new H(k);
    s.Add(0, h.cb);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_add_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_add_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S09: `Dictionary<int, Fn>.Add` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_add_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[0]();
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      s.Add(0, lambda() => i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_add_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_add_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S09: the `Dictionary<int, Fn>` indexer set `s[0] := v` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_set_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: Dictionary<int, Fn>, k: int)
    var h := new H(k);
    s[0] := h.cb;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_set_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_set_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S09: the `Dictionary<int, Fn>` indexer set `s[0] := v` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_set_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[0]();
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      s[0] := lambda() => i;
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_set_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_set_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S09: `Dictionary<int, Fn>.TryAdd` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_tryadd_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: Dictionary<int, Fn>, k: int)
    var h := new H(k);
    if s.TryAdd(0, h.cb) then end;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_tryadd_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_tryadd_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S09: `Dictionary<int, Fn>.TryAdd` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_tryadd_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[0]();
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      if s.TryAdd(0, lambda() => i) then end;
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_tryadd_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_tryadd_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S10: `SortedDictionary<int, Fn>.Add` stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_sdict_add_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: SortedDictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: SortedDictionary<int, Fn>, k: int)
    var h := new H(k);
    s.Add(0, h.cb);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: SortedDictionary<int, Fn> := new SortedDictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           sdict_add_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_sdict_add_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S10: `SortedDictionary<int, Fn>.Add` stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_sdict_add_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: SortedDictionary<int, Fn>): int
    return s[0]();
  end Read;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: SortedDictionary<int, Fn> := new SortedDictionary<int, Fn>();
      s.Add(0, lambda() => i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           sdict_add_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_sdict_add_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S11: a one-entry dictionary literal `[0: v]` returned from a method stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_dict_lit_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Mk(k: int): owned Dictionary<int, Fn>
    var h := new H(k);
    return [0: h.cb];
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

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_lit_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_lit_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S11: a one-entry dictionary literal `[0: v]` returned from a method stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_dict_lit_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Mk(k: int): owned Dictionary<int, Fn>
    return [0: lambda() => k];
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

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_lit_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_dict_lit_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S35: a catch guard `when d.TryAdd(0, v)` (the S09 TryAdd arm reached through §31.1) stores a BORROWED function value (the field of a holder `h` that dies at the end of `Fill`). The container must take its own reference. RED on base: heap-use-after-free.
static const char* k_catch_guard_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Fill(d: Dictionary<int, Fn>, k: int)
    var h := new H(k);
    try
      throw new InvalidOperationException("x");
    catch
      var e: InvalidOperationException when d.TryAdd(0, h.cb) => do var z := 0; end
    end try;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var d := new Dictionary<int, Fn>();
      Program.Fill(d, i);
      t := t + d[0]();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           catch_guard_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_catch_guard_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S35: a catch guard `when d.TryAdd(0, v)` (the S09 TryAdd arm reached through §31.1) stores a FRESH lambda (a +1 temporary). The container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_catch_guard_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Fill(d: Dictionary<int, Fn>, k: int)
    try
      throw new InvalidOperationException("x");
    catch
      var e: InvalidOperationException when d.TryAdd(0, lambda() => k) => do var z := 0; end
    end try;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var d := new Dictionary<int, Fn>();
      Program.Fill(d, i);
      t := t + d[0]();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           catch_guard_fresh_function_value_is_released_with_the_container_spec_28_9_v0_360) {
    BEZEL_EXPECT_EQ(runOut(k_catch_guard_fresh_function_value_is_released_with_the_container), "19900\n");
}

// S09/S10 give-back: `Dictionary<int, Fn>` indexer set over an occupied key. The slot must release the DISPLACED fresh lambda (§28.9: released exactly once when the holder lets go); the replacement is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_dict_indexer_overwrite_releases_the_displaced_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: Dictionary<int, Fn>, k: int)
    s.Add(0, lambda() => k);
    s[0] := lambda() => k + 1;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_indexer_overwrite_releases_the_displaced_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_indexer_overwrite_releases_the_displaced_function_value), "20100\n");
}

// S09/S10 give-back: `Dictionary<int, Fn>.Remove`. The removed slot must release its function value; the survivor is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_dict_remove_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[1]();
  end Read;
  static method Fill(s: Dictionary<int, Fn>, k: int)
    s.Add(0, lambda() => k);
    s.Add(1, lambda() => k + 1);
    if s.Remove(0) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_remove_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_remove_releases_the_removed_function_value), "20100\n");
}

// S09/S10 give-back: `SortedDictionary<int, Fn>` indexer set over an occupied key. The slot must release the DISPLACED fresh lambda (§28.9: released exactly once when the holder lets go); the replacement is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_sdict_indexer_overwrite_releases_the_displaced_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: SortedDictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: SortedDictionary<int, Fn>, k: int)
    s.Add(0, lambda() => k);
    s[0] := lambda() => k + 1;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: SortedDictionary<int, Fn> := new SortedDictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           sdict_indexer_overwrite_releases_the_displaced_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_sdict_indexer_overwrite_releases_the_displaced_function_value), "20100\n");
}

// S09/S10 give-back: `SortedDictionary<int, Fn>.Remove`. The removed slot must release its function value; the survivor is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_sdict_remove_releases_the_removed_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: SortedDictionary<int, Fn>): int
    return s[1]();
  end Read;
  static method Fill(s: SortedDictionary<int, Fn>, k: int)
    s.Add(0, lambda() => k);
    s.Add(1, lambda() => k + 1);
    if s.Remove(0) then end if;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: SortedDictionary<int, Fn> := new SortedDictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           sdict_remove_releases_the_removed_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_sdict_remove_releases_the_removed_function_value), "20100\n");
}

// S09 give-back: `Dictionary<int, Fn>.Clear`. Clear must release every stored function value; the entry added after it is released with the container. RED on base: LeakSanitizer (1000 allocations over 200 iterations).
static const char* k_dict_clear_releases_every_function_value = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: Dictionary<int, Fn>): int
    return s[1]();
  end Read;
  static method Fill(s: Dictionary<int, Fn>, k: int)
    s.Add(0, lambda() => k);
    s.Clear();
    s.Add(1, lambda() => k);
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: Dictionary<int, Fn> := new Dictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           dict_clear_releases_every_function_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_dict_clear_releases_every_function_value), "19900\n");
}

// S10 asymmetric arm: the `SortedDictionary<int, Fn>` INDEXER SET (a separate arm from Add) stores a BORROWED function value (the field of a holder that dies at the end of `Fill`). The slot must take its own reference. RED on base: heap-use-after-free.
static const char* k_sdict_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: SortedDictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: SortedDictionary<int, Fn>, k: int)
    var h := new H(k);
    s[0] := h.cb;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: SortedDictionary<int, Fn> := new SortedDictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           sdict_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_sdict_indexer_set_borrowed_function_value_stays_callable_after_its_holder_dies), "20100\n");
}

// S10 asymmetric arm: the `SortedDictionary<int, Fn>` indexer set stores a FRESH lambda; the container's teardown must release it. RED on base: LeakSanitizer (600 allocations over 200 iterations).
static const char* k_sdict_indexer_set_fresh_function_value_is_released_with_the_container = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Program
  static method Read(s: SortedDictionary<int, Fn>): int
    return s[0]();
  end Read;
  static method Fill(s: SortedDictionary<int, Fn>, k: int)
    s[0] := lambda() => k;
  end Fill;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var s: SortedDictionary<int, Fn> := new SortedDictionary<int, Fn>();
      Program.Fill(s, i);
      t := t + Program.Read(s);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_a_dictionary_9543,
           sdict_indexer_set_fresh_function_value_is_released_with_the_container_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_sdict_indexer_set_fresh_function_value_is_released_with_the_container), "19900\n");
}
