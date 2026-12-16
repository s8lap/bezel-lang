// #10670 (#9543 uniform-plus-one campaign; ownership leak): a closure passed to a
// built-in collection member at a position the collection COMPARES keeps an
// Object-scan reference OF ITS OWN that only a STORE gives back.
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: a function value is
// runtime-managed, so its closure object is released exactly once, when its
// last holder lets go. §28.11 (v0.361), *Element-slot policy*: a built-in
// collection's `Object` element / key slot is a SHARED reference — the store
// takes a reference of its own and gives it back when the slot goes away.
//
// THE DEFECT. The comparison of a built-in `Set<Object>` / `Dictionary<Object, V>`
// is the OCCUPANT's user `Equals`, which may keep the argument anywhere, so the
// call site keeps a reference of its own for the scanned argument
// (`keepFnValueAtObjectScan`). That reference is the SLOT's when the member
// STORES the argument (the store's own take adopts it). Where NOTHING is stored
// — a compare-only member (`Contains` / `ContainsKey`), a `TryAdd` on a present
// element or key, a duplicate `Add` — no store adopts it and nothing gave it
// back: one closure leaked per call.
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LeakSanitizer): a row
// passes iff the program runs to exit code 0 with no sanitizer finding and
// prints the hand-derived total. Each program loops 200 times, so a per-call
// leak fires (LeakSanitizer's noise needs the amplification).
//
// EVERY ROW IS RED on r30-c1 without the fix (LeakSanitizer, 600 allocations:
// 200 x the closure's cell + env + payload) and GREEN with it.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

// The program's stdout when it compiled, ran to exit code 0 and no memory
// error fired; a marker otherwise (a sanitizer abort produces no stdout).
std::string runOut(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// ROW 1 of the issue's table: `Set<Object>`. The closure LOCAL the body
// reassigns is passed to `TryAdd` for an element the set already holds, so
// `TryAdd` returns false and stores nothing. Before the fix the call site kept
// a reference of its own for the scanned argument — a reference the store would
// have handed to the slot — and with no store nothing gave it back: one closure
// leaked per call (600 allocations over 200 calls).
// Total: sum over i<200 of 0 (TryAdd returned false) + 7 (the reassignment's
// value) = 200 * 7 = 1400.
static const char* k_set_tryadd_on_a_present_element =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var s := new Set<Object>();
      s.Add(f);
      var c := s.TryAdd(f);
      f := Mk(7);
      total := total + (if c then 100 else 0) + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_compared_pos_keep_10670,
           set_object_tryadd_on_a_present_element_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_set_tryadd_on_a_present_element),
        "1400\n");
}

// ROW 2 of the issue's table: `Set<Object>`. `Contains` COMPARES its argument
// with the occupants and stores nothing at all, so the call site held a
// reference of its own that no store could ever adopt.
// Total: sum over i<200 of 100 (the element is present) + 7 (the
// reassignment's value) = 200 * 107 = 21400.
static const char* k_set_contains_compares_and_stores_nothing =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var s := new Set<Object>();
      s.Add(f);
      var c := s.Contains(f);
      f := Mk(7);
      total := total + (if c then 100 else 0) + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_compared_pos_keep_10670,
           set_object_contains_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_set_contains_compares_and_stores_nothing),
        "21400\n");
}

// ROW 3 of the issue's table: `Set<Object>`. The DUPLICATE `Add` — the
// element is already in the set, so the dedup scan finds it and the member
// appends nothing.
// Total: sum over i<200 of 7 (the reassignment's value) = 200 * 7 = 1400.
static const char* k_set_duplicate_add_stores_nothing =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var s := new Set<Object>();
      s.Add(f);
      s.Add(f);
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_compared_pos_keep_10670,
           set_object_duplicate_add_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_set_duplicate_add_stores_nothing),
        "1400\n");
}

// ROW 4 of the issue's table: `Dictionary<Object, int>`. The KEY is the
// COMPARED position (the bucket probe); `TryAdd` on a key the table already
// holds returns false and stores nothing.
// Total: sum over i<200 of 0 (TryAdd returned false) + 7 (the reassignment's
// value) = 200 * 7 = 1400.
static const char* k_dict_tryadd_on_a_present_key =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var d := new Dictionary<Object, int>();
      d.Add(f, 1);
      var c := d.TryAdd(f, 2);
      f := Mk(7);
      total := total + (if c then 100 else 0) + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_compared_pos_keep_10670,
           dictionary_object_tryadd_on_a_present_key_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_tryadd_on_a_present_key),
        "1400\n");
}

// ROW 5 of the issue's table: `Dictionary<Object, int>`. `ContainsKey` probes
// the KEY and stores nothing at all.
// Total: sum over i<200 of 100 (the key is present) + 7 (the reassignment's
// value) = 200 * 107 = 21400.
static const char* k_dict_containskey_compares_and_stores_nothing =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var d := new Dictionary<Object, int>();
      d.Add(f, 1);
      var c := d.ContainsKey(f);
      f := Mk(7);
      total := total + (if c then 100 else 0) + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_compared_pos_keep_10670,
           dictionary_object_containskey_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_containskey_compares_and_stores_nothing),
        "21400\n");
}

// The SAME defect, the FRESH PRODUCER half: the argument is a statement temp
// (`Mk(i)`, a producer the scan keep STEALS) rather than a local it retains.
// `Contains` compares it with the occupants and stores nothing, so the
// producer's own reference was never given back either. A fix that gave back
// only a LOCAL's reference would leave this row red.
// Total: sum over i<200 of 0 (the two closures are not equal, so `Contains`
// answers false) = 0.
static const char* k_set_contains_of_a_fresh_closure_producer =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var s := new Set<Object>();
      s.Add(Mk(3));
      var c := s.Contains(Mk(i));
      total := total + (if c then 100 else 0);
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_compared_pos_keep_10670,
           set_object_contains_of_a_fresh_closure_producer_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_set_contains_of_a_fresh_closure_producer),
        "0\n");
}

// ROW 7 — the NESTED shape: a member call in ANOTHER member call's argument.
// The inner `Contains` compares its argument (the closure) with the set's
// occupants and stores nothing, so it took a reference of its own; the outer
// `Add` STORES the same closure as the dictionary's key, so the outer call's
// keep is the SLOT's and must stay the slot's.
//
// This row pins the give-back PER VALUE: the inner call may give back only its
// OWN keep, never the outer call's. A give-back by POSITION (the runtime
// popping its own stack) took the outer call's keep back here and released the
// closure twice — the runtime's own guard fired ("refcount over-release
// (closure)"). RED on r30-c1 for the inner `Contains`'s own leak
// (LeakSanitizer, 600 allocations).
// Total: sum over i<200 of 0 (the set is empty, so `Contains` answered false)
// + 7 (the reassignment's value) = 200 * 7 = 1400.
static const char* k_nested_member_call_gives_back_only_its_own_keep =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var s := new Set<Object>();
      var d := new Dictionary<Object, int>();
      d.Add(f, (if s.Contains(f) then 100 else 0));
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_compared_pos_keep_10670,
           nested_member_call_gives_back_only_its_own_scan_keep_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_nested_member_call_gives_back_only_its_own_keep),
        "1400\n");
}
