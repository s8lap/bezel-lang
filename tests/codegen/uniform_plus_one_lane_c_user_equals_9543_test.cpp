// #9543 lane C fix-forward (R44 review rev-c89, Finding 1): a function value
// boxed at `Object` and compared by a USER `Equals` must not be released while
// that `Equals` still holds it.
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: a function value is
// runtime-managed and the runtime manages the closure object, so a function
// value a program can still reach must stay callable. §9.6: `Set<Object>.Add` /
// `TryAdd` and a `Dictionary<Object, V>` key insert compare the scanned item
// with each occupant by the occupant's `Equals` (a user override is
// dispatched), and that override may keep its argument in a field.
//
// THE DEFECT (lane C as of 904fc318d). The dedup scan read the paired container
// as compare-only (no lend), the slot adopted the fresh lambda's reference, and
// `Clear` gave it back unlent, freeing the closure that `sp.last` still held:
// heap-use-after-free. On r30-c1 the lambda leaks instead (never released).
//
// THE ORACLE. `runAotCheckedLenient`: generated-code ASan on, LeakSanitizer OFF.
// The base leaks by design of the pre-pairing lowering, so the row asserts the
// absence of a memory error and the printed sum, not leak-freedom. A UAF aborts
// with no stdout, which can never equal the expected sum.
//   Set rows:  the kept lambda returns k (k = 0..199): sum = 19900.
//   Dict row:  the kept value is the method group `Program.G` (returns 7), the
//              Spy's hash is `G`'s so the stored Spy's `Equals` runs: 200 * 7 = 1400.
// RED on 904fc318d (heap-use-after-free), GREEN with the fix; leak-only on r30-c1.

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

// Set<Object>.Add: the stored Spy's `Equals` keeps the fresh lambda it is compared with; `Clear` follows.
static const char* k_set_obj_add_user_equals_keeps_fresh_fn = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Spy
  public last: Object?;
  public X: int;
  public constructor(x: int) this.X := x; this.last := null; end constructor;
  public override method Equals(other: Object?): bool
    this.last := other;
    return false;
  end Equals;
  public override method GetHashCode(): int => 0;
end Spy;
public class Program
  static method Fill(s: Array<Object>, k: int)
    var h := new H(k);
    s.Add(h.cb);
  end Fill;
  static method T(k: int): int
    var sp := new Spy(k);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    s.Add(lambda() => k);
    s.Clear();
    var l := sp.last;
    if l is Fn then return (l! as Fn)!(); end if;
    return k;
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_user_equals_9543,
           set_obj_add_user_equals_keeps_fresh_fn_no_uaf_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOutNoUaf(k_set_obj_add_user_equals_keeps_fresh_fn), "19900\n");
}

// Set<Object>.TryAdd: the same, through the TryAdd arm's own scan.
static const char* k_set_obj_tryadd_user_equals_keeps_fresh_fn = R"BZL(
module M;
import System;
type Fn := () -> int;
public class H
  public cb: Fn;
  public constructor(k: int) this.cb := lambda() => k + 1; end constructor;
end H;
public class Spy
  public last: Object?;
  public X: int;
  public constructor(x: int) this.X := x; this.last := null; end constructor;
  public override method Equals(other: Object?): bool
    this.last := other;
    return false;
  end Equals;
  public override method GetHashCode(): int => 0;
end Spy;
public class Program
  static method Fill(s: Array<Object>, k: int)
    var h := new H(k);
    s.Add(h.cb);
  end Fill;
  static method T(k: int): int
    var sp := new Spy(k);
    var s: Set<Object> := new Set<Object>();
    s.Add(sp);
    _ := s.TryAdd(lambda() => k);
    s.Clear();
    var l := sp.last;
    if l is Fn then return (l! as Fn)!(); end if;
    return k;
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_user_equals_9543,
           set_obj_tryadd_user_equals_keeps_fresh_fn_no_uaf_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOutNoUaf(k_set_obj_tryadd_user_equals_keeps_fresh_fn), "19900\n");
}

// Dictionary<Object, int> key insert: a hash collision makes the stored Spy key's `Equals` keep the probed function key.
static const char* k_dict_objkey_user_equals_keeps_fn_key = R"BZL(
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
  static method T(k: int): int
    var sp := new Spy(Program.HashOfG());
    var d := new Dictionary<Object, int>();
    d[sp] := 1;
    d[Program.G] := 2;
    d.Clear();
    var l := sp.last;
    if l is Fn then return (l! as Fn)!(); end if;
    return k;
  end T;
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.T(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_lane_c_user_equals_9543,
           dict_objkey_user_equals_keeps_fn_key_no_uaf_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOutNoUaf(k_dict_objkey_user_equals_keeps_fn_key), "1400\n");
}
