// #10679 (#9543 uniform-plus-one campaign; ownership leak): the built-in
// dictionary's INDEXER read (`d[key]`) at a COMPARED `Object` key position
// keeps the Object-scan reference OF ITS OWN that only a STORE gives back.
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: a function value is
// runtime-managed, so its closure object is released exactly once, when its
// last holder lets go. §28.11 (v0.361), *Element-slot policy*: a built-in
// collection's `Object` element / key slot is a SHARED reference — the store
// takes a reference of its own and gives it back when the slot goes away.
//
// THE DEFECT. The built-in dictionary's KEY position is a COMPARED position
// (#10436's `FnObjSite::compared` table marks `{"Dictionary", "[]", 0, "key",
// 0}`): the table is probed with the key, and the comparison is the occupant's
// user `Equals`, which may keep the argument anywhere — so the call site keeps
// a reference of its own for the scanned argument
// (`keepFnValueAtObjectScan`). That reference is the SLOT's when the member
// STORES the argument (the store's own take adopts it). An indexer READ
// stores NOTHING, so no store adopts it — and, unlike a member CALL, an
// indexer read has no call boundary at which the reference could be given
// back: one closure leaked per read.
//
// #10670 gave the pending scan keep back at a CALL's boundary; the indexer is
// a boundary of its own, and the give-back is the SAME one (#10670's
// `emitObjFnScanKeepGiveBack` / the runtime's `bz_objfn_scan_keep_end`, with
// the same sighting rule: a user `Equals` that kept the value keeps the
// reference alive).
//
// THE ORACLE. `runAotChecked` (generated-code ASan + LeakSanitizer): a row
// passes iff the program runs to exit code 0 with no sanitizer finding and
// prints the hand-derived total. Each program loops 200 times, so a per-read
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

// ROW 1 — the issue's own repro, verbatim: `Dictionary<Object, int>`, the
// indexer read at a COMPARED `Object` key position. The read stores nothing,
// so the reference of its own the scan keep took was never given back: one
// closure leaked per read (600 allocations over 200 reads).
// Total: sum over i<200 of 1 (the value read) + 7 (the reassignment's
// value) = 200 * 8 = 1600.
static const char* k_dict_object_indexer_read =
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
      var v := d[f];
      f := Mk(7);
      total := total + v + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_read_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_read),
        "1600\n");
}

// ROW 2 — the same read with a FUNCTION-typed value slot
// (`Dictionary<Object, Fn>`). The value slot is a paired function slot, so
// the read's own "reference out" bookkeeping is in play as well: the
// give-back must not land between the value's read and its confirmation, or
// the VALUE would leak instead of the key.
// Total: sum over i<200 of 1 (the value read) + 7 (the reassignment's
// value) = 200 * 8 = 1600.
static const char* k_dict_object_indexer_read_of_a_function_value =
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
      var d := new Dictionary<Object, Fn>();
      d.Add(f, Mk(1));
      var v := d[f];
      f := Mk(7);
      total := total + v() + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_read_of_a_function_value_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_read_of_a_function_value),
        "1600\n");
}

// ROW 3 — the same read with a STRING-typed value slot
// (`Dictionary<Object, string>`). The leak is the KEY's, not the value
// slot's: the value is a string, which the value slot owns by its own rule.
// Total: sum over i<200 of 1 (the value's length) + 7 (the reassignment's
// value) = 200 * 8 = 1600.
static const char* k_dict_object_indexer_read_of_a_string_value =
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
      var d := new Dictionary<Object, string>();
      d.Add(f, "x");
      var v := d[f];
      f := Mk(7);
      total := total + v.Length + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_read_of_a_string_value_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_read_of_a_string_value),
        "1600\n");
}

// ROW 4 — the same read with a CLASS-typed value slot
// (`Dictionary<Object, Box>`). The value is a class instance, so the value
// slot is a class-owned slot and the read's value is a borrow: the leak the
// fix closes is still the KEY's.
// Total: sum over i<200 of i (the value read) + 7 (the reassignment's value)
// = 19900 + 1400 = 21300.
static const char* k_dict_object_indexer_read_of_a_class_value =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Box
  private _v: int := 0;
  public constructor(v: int) _v := v; end constructor;
  public method Get(): int return _v; end Get;
end Box;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Mk(i);
      var d := new Dictionary<Object, Box>();
      var b := new Box(i);
      d.Add(f, b);
      var v := d[f];
      f := Mk(7);
      total := total + v.Get() + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_read_of_a_class_value_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_read_of_a_class_value),
        "21300\n");
}

// ROW 5 — the indexer SET (`d[key] := v`), the same COMPARED key position
// (the issue says so too). The key is ALREADY PRESENT, so the store
// overwrites the value and stores no key: nothing adopted the reference the
// scan keep took, so the give-back has to release it.
// Total: sum over i<200 of 7 (the reassignment's value) = 1400.
static const char* k_dict_object_indexer_set_on_a_present_key =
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
      d[f] := 2;
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_set_on_a_present_key_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_set_on_a_present_key),
        "1400\n");
}

// ROW 6 — the indexer SET whose key is ABSENT: the store INSERTS the key, so
// the slot takes a reference of its own and the give-back must NOT release
// the keep (a release here would leave the table holding a dangling key).
// The key is read back afterwards, so a use-after-free would fire.
//
// This row pins the give-back's "a slot holds it" half: a give-back that
// always released would keep this row green but turn the table's key into a
// dangling pointer (and the read back would read freed memory).
// Total: sum over i<200 of 2 (the value read back) + i (the key's own
// value) = 400 + 19900 = 20300.
static const char* k_dict_object_indexer_set_on_an_absent_key_inserts =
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
      d[f] := 2;
      var v := d[f];
      total := total + v + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_set_on_an_absent_key_inserts_keeps_the_slot_reference_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_set_on_an_absent_key_inserts),
        "20300\n");
}

// ROW 7 — the ABSENT-KEY read: the read raises KeyNotFoundException, which
// LEAVES the read (the error block ends in `br unwindBB()`), so a give-back
// emitted after the throw would never run and the reference would leak on
// that path too. The exception is CAUGHT, so the loop continues and the leak
// is visible.
// Total: sum over i<200 of 1 (the catch arm) + 7 (the reassignment's value)
// = 200 * 8 = 1600.
static const char* k_dict_object_indexer_read_of_an_absent_key_caught =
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
      d.Add(Mk(1000), 1);
      try
        var v := d[f];
        total := total + v;
      catch KeyNotFoundException => total := total + 1; end;
      f := Mk(7);
      total := total + f();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_read_of_an_absent_key_caught_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_read_of_an_absent_key_caught),
        "1600\n");
}

// ROW 8 — the FRESH-PRODUCER half: the key is a producer the scan keep
// STEALS (`Mk(i)`), not a local it retains. A fix that gave back only a
// local's reference would leave this row red.
// Total: sum over i<200 of 1 (the catch arm) = 200.
static const char* k_dict_object_indexer_read_of_a_fresh_producer_key_caught =
    R"BZL(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var d := new Dictionary<Object, int>();
      d.Add(Mk(1000), 1);
      try
        var v := d[Mk(i)];
        total := total + v;
      catch KeyNotFoundException => total := total + 1; end;
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_indexer_keep_10679,
           dictionary_object_indexer_read_of_a_fresh_producer_key_caught_gives_the_scan_keep_back_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(
        runOut(k_dict_object_indexer_read_of_a_fresh_producer_key_caught),
        "200\n");
}
