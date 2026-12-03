// #9543 lane C (R44 reviews rev-c89 Finding 1 and rev2-c89 Finding A): a
// function value boxed at `Object` and compared by a USER `Equals` must not be
// released while that `Equals` still holds it.
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: a function value is
// runtime-managed ("the type's lifetime is managed by the runtime without user
// involvement"), so a function value a program can still reach must stay
// callable. §9.6: a `Set<Object>` / `Array<Object>` / `Dictionary<Object, V>`
// built-in that compares its argument with the occupants does so by the
// occupant's `Equals` (a user override is dispatched), and that override may
// keep its argument in a field.
//
// THE ORACLE. `runAotCheckedLenient`: generated-code ASan on, LeakSanitizer OFF.
// Before the pairing (r30-c1) every function value here leaks (it is never
// released), and with a user `Equals` that keeps the value it still must: the
// rows assert the absence of a memory error and the printed sums, not
// leak-freedom. A use-after-free aborts with no stdout, which can never equal
// the expected text. Each case's kept function value returns k (k = 0..199,
// sum 19900), except the Dictionary key case of the first row, whose key is
// the method group `Program.G` (returns 7: 200 * 7 = 1400).
//
// BOTH ROWS ARE BOUNDARY CONTROLS (green on r30-c1, where the values leak):
// each pins a wrong lowering of the pairing itself, named on the row. The
// single-case programs live in the conformance corpus candidates.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotCheckedLenient;

namespace {

std::string runOutNoUaf(const std::string& prog) {
    auto r = runAotCheckedLenient(prog);
    if (!r.ran) return "<did-not-run>";
    if (r.exitCode != 0) return "<exit " + std::to_string(r.exitCode) + ">";
    return r.stdoutText;
}

}  // namespace

// CONTROL 1, the CONTAINER side (rev-c89 Finding 1). The stored Spy's `Equals`
// keeps the fresh function value a dedup scan compares it with
// (`Set<Object>.Add`, `Set<Object>.TryAdd`, a colliding `Dictionary<Object,
// int>` key insert); the container then adopts that value's reference and
// `Clear` gives it back.
// WRONG FIX IT CATCHES: reading the paired container as compare-only during
// the scan (no lend), as lane C did at 904fc318d: `Clear` then frees the
// closure `sp.last` still holds (heap-use-after-free on the first case).
static const char* k_user_equals_keeps_scanned_fresh_fn = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Spy
  public last: Object?;
  public H: int;
  public constructor(h: int) this.H := h; this.last := null; end constructor;
  public override method Equals(other: Object?): bool
    this.last := other;
    return false;
  end Equals;
  public override method GetHashCode(): int => this.H;
end Spy;
public class Program
  static method G(): int => 7;
  static method HashOfG(): int
    var o: Object := Program.G;
    return o.GetHashCode();
  end HashOfG;
  static method Kept(sp: Spy, k: int): int
    var l := sp.last;
    if l is Fn then return (l! as Fn)!(); end if;
    return k;
  end Kept;
  static method SetAdd(k: int): int
    var sp := new Spy(0);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    s.Add(lambda() => k);
    s.Clear();
    return Program.Kept(sp, k);
  end SetAdd;
  static method SetTryAdd(k: int): int
    var sp := new Spy(0);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    _ := s.TryAdd(lambda() => k);
    s.Clear();
    return Program.Kept(sp, k);
  end SetTryAdd;
  static method DictKey(k: int): int
    var sp := new Spy(Program.HashOfG());
    var d := new Dictionary<Object, int>();
    d[sp] := 1;
    d[Program.G] := 2;
    d.Clear();
    return Program.Kept(sp, k);
  end DictKey;
  public static method Main(): int
    var a := 0;
    var b := 0;
    var c := 0;
    for var i in 0 ..< 200 do
      a := a + Program.SetAdd(i);
      b := b + Program.SetTryAdd(i);
      c := c + Program.DictKey(i);
    end for;
    Console.WriteLine(a);
    Console.WriteLine(b);
    Console.WriteLine(c);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_user_equals_9543,
           container_scan_user_equals_keeps_fresh_fn_no_uaf_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOutNoUaf(k_user_equals_keeps_scanned_fresh_fn),
                    "19900\n19900\n1400\n");
}

// CONTROL 2, the ARGUMENT side (rev2-c89 Finding A). The scanned argument is a
// closure LOCAL whose scope ends before the kept copy is called: the query
// scans (`Set<Object>` / `Array<Object>` `Remove` and `Contains`, one with a
// boxed capture cell; `Dictionary<Object, int>` `ContainsKey` and `Remove`
// under a forced hash collision) and the stores that find a duplicate and
// store nothing (`Set.Add`, `Set.TryAdd`, `Dictionary.TryAdd`, with an
// `Equals` that answers true).
// WRONG FIX IT CATCHES: arming the local's scope-end release because the
// built-in "only compares" its argument, with no reference held for what a
// user `Equals` kept, as lane C did at a82d1a6ce: the scope end frees the
// closure `sp.last` still holds (heap-use-after-free on every case).
static const char* k_user_equals_keeps_scanned_local_fn = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Spy
  public last: Object?;
  public Ret: bool;
  public H: int;
  public constructor(ret: bool) this.Ret := ret; this.H := 0; this.last := null; end constructor;
  public override method Equals(other: Object?): bool
    this.last := other;
    return this.Ret;
  end Equals;
  public override method GetHashCode(): int => this.H;
end Spy;
public class Program
  static method Kept(sp: Spy, k: int): int
    var l := sp.last;
    if l is Fn then return (l! as Fn)!(); end if;
    return k;
  end Kept;
  static method SetRemove(k: int): int
    var sp := new Spy(false);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    do
      var f: Fn := lambda() => k;
      _ := s.Remove(f);
    end do;
    return Program.Kept(sp, k);
  end SetRemove;
  static method SetContains(k: int): int
    var sp := new Spy(false);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    do
      var f: Fn := lambda() => k;
      _ := s.Contains(f);
    end do;
    return Program.Kept(sp, k);
  end SetContains;
  static method ArrRemove(k: int): int
    var sp := new Spy(false);
    var a: Array<Object> := new Array<Object>();
    a.Add(sp);
    do
      var f: Fn := lambda() => k;
      _ := a.Remove(f);
    end do;
    return Program.Kept(sp, k);
  end ArrRemove;
  static method ArrContainsCell(k: int): int
    var sp := new Spy(false);
    var a: Array<Object> := new Array<Object>();
    a.Add(sp);
    do
      var n := k;
      var f: Fn := lambda() => n;
      n := n + 0;
      _ := a.Contains(f);
    end do;
    return Program.Kept(sp, k);
  end ArrContainsCell;
  static method DictContainsKey(k: int): int
    var sp := new Spy(false);
    var d: Dictionary<Object, int> := new Dictionary<Object, int>();
    do
      var f: Fn := lambda() => k;
      sp.H := f.GetHashCode();
      d.Add(sp, 1);
      _ := d.ContainsKey(f);
    end do;
    return Program.Kept(sp, k);
  end DictContainsKey;
  static method DictRemove(k: int): int
    var sp := new Spy(false);
    var d: Dictionary<Object, int> := new Dictionary<Object, int>();
    do
      var f: Fn := lambda() => k;
      sp.H := f.GetHashCode();
      d.Add(sp, 1);
      _ := d.Remove(f);
    end do;
    return Program.Kept(sp, k);
  end DictRemove;
  static method SetAddDuplicate(k: int): int
    var sp := new Spy(true);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    do
      var f: Fn := lambda() => k;
      s.Add(f);
    end do;
    return Program.Kept(sp, k);
  end SetAddDuplicate;
  static method SetTryAddDuplicate(k: int): int
    var sp := new Spy(true);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    do
      var f: Fn := lambda() => k;
      _ := s.TryAdd(f);
    end do;
    return Program.Kept(sp, k);
  end SetTryAddDuplicate;
  static method DictTryAddDuplicate(k: int): int
    var sp := new Spy(true);
    var d: Dictionary<Object, int> := new Dictionary<Object, int>();
    do
      var f: Fn := lambda() => k;
      sp.H := f.GetHashCode();
      d.Add(sp, 1);
      _ := d.TryAdd(f, 2);
    end do;
    return Program.Kept(sp, k);
  end DictTryAddDuplicate;
  public static method Main(): int
    var t := new Array<int>();
    for var j in 0 ..< 9 do t.Add(0); end for;
    for var i in 0 ..< 200 do
      t[0] := t[0] + Program.SetRemove(i);
      t[1] := t[1] + Program.SetContains(i);
      t[2] := t[2] + Program.ArrRemove(i);
      t[3] := t[3] + Program.ArrContainsCell(i);
      t[4] := t[4] + Program.DictContainsKey(i);
      t[5] := t[5] + Program.DictRemove(i);
      t[6] := t[6] + Program.SetAddDuplicate(i);
      t[7] := t[7] + Program.SetTryAddDuplicate(i);
      t[8] := t[8] + Program.DictTryAddDuplicate(i);
    end for;
    for var j in 0 ..< 9 do Console.WriteLine(t[j]); end for;
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_user_equals_9543,
           argument_scan_user_equals_keeps_local_fn_no_uaf_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOutNoUaf(k_user_equals_keeps_scanned_local_fn),
                    "19900\n19900\n19900\n19900\n19900\n19900\n19900\n19900\n19900\n");
}
