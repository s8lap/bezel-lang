// fix #10254 (#9543 blocking sink 1, the Object view): a function value kept
// in a user `Object?` FIELD and read back into an `Object` local.
//
// THE DEFECT (MEASURED under ASan + LeakSanitizer, 200 iterations, on lane G's
// tip 510a26f99): every program below leaked its closures (600 or 800
// allocations). The field `Spy.last` was not a counted slot: its one read
// binds a local (`var l := sp.last;`), and a local bound from the field would
// have held a reference the field could drop by being overwritten (or its
// holder disposed) while the local still read it. So the field kept no
// reference of its own and released none, and the caller passing the value
// to `Keep(o: Object)` kept one for it that nobody ever gave back.
//
// THE RULE. §28.9 (v0.361), *Runtime-managed types*: "Runtime management
// governs the *function value itself* -- the heap-allocated closure object
// that backs it". §8.1: a function type reaches `Object` through its
// reference-type heap representation, so a slot that holds the value at
// `Object` holds the closure, and must hold a reference of its own while it
// can still reach it -- no more (a leak) and no less (a release under a live
// reader).
//
// THE FIX. The local is a counted slot: it retains a function value it binds
// from the field and releases it at its own scope end, so the field may be
// overwritten or die under it; the field then stays counted (retain at the
// store, release on displacement and at the holder's disposal), and the
// `Object` formal the value is stored through stays borrowed.
//
// THE ORACLE. `runAotChecked` (ASan + leak check) with the exact stdout: a
// leak or a use-after-free fails the row. Each program sums the kept
// closure's result over k = 0..199 (19900).
//
// per §28.9, §8.1 (v0.361)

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

// The literal repro of #10254: `Keep(o: Object)` stores its formal into
// `last`; the caller's local `f` is released at `Mk`'s return, `g` at the end
// of the `do` block, and `last` is then the only holder. RED on 510a26f99:
// leak (600 allocations).
static const char* k_issue_repro_object_field_read_into_local = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Spy
  public last: Object?;
  public constructor() this.last := null; end constructor;
  public method Keep(o: Object)
    this.last := o;
  end Keep;
end Spy;
public class Program
  static method Mk(sp: Spy, k: int): Fn
    var f: Fn := lambda() => k;
    sp.Keep(f);
    return f;
  end Mk;
  static method T(k: int): int
    var sp := new Spy();
    do
      var g := Program.Mk(sp, k);
    end do;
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

BEZEL_TEST(codegen_uniform_plus_one_object_view_10254,
           issue_repro_object_field_kept_value_read_into_a_local_is_released_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_issue_repro_object_field_read_into_local), "19900\n");
}

// The field is OVERWRITTEN while the local still reads its old occupant: the
// local's own reference keeps it callable (it prints k, not 1000). RED on
// 510a26f99: leak (800 allocations). A fix that counted the field but left
// the local a borrow is a heap-use-after-free here.
static const char* k_overwrite_while_held = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Spy
  public last: Object?;
  public constructor() this.last := null; end constructor;
  public method Keep(o: Object)
    this.last := o;
  end Keep;
end Spy;
public class Program
  static method T(k: int): int
    var sp := new Spy();
    sp.Keep(lambda() => k);
    var l := sp.last;
    sp.Keep(lambda() => 1000);
    if l is Fn then return (l! as Fn)!(); end if;
    return 0;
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

BEZEL_TEST(codegen_uniform_plus_one_object_view_10254,
           field_overwritten_while_the_local_reads_its_old_occupant_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_overwrite_while_held), "19900\n");
}

// The field's HOLDER is disposed (`sp := new Spy()`) and the caller's own
// local rebound while the local still reads the value. RED on 510a26f99: leak
// (600 allocations). A borrowed local is a heap-use-after-free here.
static const char* k_holder_dies_while_held = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Spy
  public last: Object?;
  public constructor() this.last := null; end constructor;
  public method Keep(o: Object)
    this.last := o;
  end Keep;
end Spy;
public class Program
  static method T(k: int): int
    var sp := new Spy();
    var f: Fn := lambda() => k;
    sp.Keep(f);
    var l := sp.last;
    sp := new Spy();
    f := lambda() => 1000;
    if l is Fn then return (l! as Fn)!(); end if;
    return 0;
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

BEZEL_TEST(codegen_uniform_plus_one_object_view_10254,
           field_holder_disposed_while_the_local_reads_its_value_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_holder_dies_while_held), "19900\n");
}

// The value reaches the formal through an `Object` local (`var o: Object :=
// f;`) and is read back in a method of the holder (`var l := this.last;`).
// RED on 510a26f99: leak (600 allocations).
static const char* k_object_local_arg_read_in_holder = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Spy
  public last: Object?;
  public constructor() this.last := null; end constructor;
  public method Keep(o: Object)
    this.last := o;
  end Keep;
  public method Run(): int
    var l := this.last;
    if l is Fn then return (l! as Fn)!(); end if;
    return 0;
  end Run;
end Spy;
public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      var sp := new Spy();
      var f: Fn := lambda() => i;
      var o: Object := f;
      sp.Keep(o);
      t := t + sp.Run();
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_object_view_10254,
           object_local_argument_read_back_in_the_holder_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_object_local_arg_read_in_holder), "19900\n");
}

// fix #10254, the `!` face: the field's one read is a callee cast of the
// field under a `!` (`(b.o! as Fn)!()`). `x!` is the value of `x`, but the
// read walk reported the read behind the `!` as an unknown use, so the
// field was declined (uncounted) and the store kept the producer's
// reference for good. RED on d7f43e310: leak (600 allocations).
static const char* k_bang_callee_cast_of_the_field = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Box
  public o: Object?;
  public constructor() this.o := null; end constructor;
end Box;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      using var b := new Box();
      b.o := Mk(i);
      total := total + (b.o! as Fn)!();
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_object_view_10254,
           callee_cast_of_the_field_under_a_bang_releases_it_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_bang_callee_cast_of_the_field), "19900\n");
}

// The same counted field, displaced by the closure it is running (through
// `this.o!` in the holder and `b.o!` in the caller): the callee cast holds
// its own reference to the running closure until the full expression ends,
// so displacing the field cannot free the running cell, and the displacing
// value is given back at the next store. RED on d7f43e310: leak (2200
// allocations).
static const char* k_bang_callee_displaces_the_field = R"BZL(
module M;
import System;
type G := (Box) -> int;
public class Box
  public o: Object?;
  public constructor() this.o := null; end constructor;
  public method Call(): int return (this.o! as G)!(this); end Call;
end Box;
public class Program
  public static method Mk(n: int): G return lambda(bx: Box) => n; end Mk;
  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      var k := i;
      b.o := lambda(bx: Box): int => do
        bx.o := Program.Mk(1);
        return k + 100;
      end;
      total := total + b.Call();
      total := total + b.Call();
      b.o := lambda(bx: Box): int => do
        bx.o := Program.Mk(2);
        return k + 7;
      end;
      total := total + (b.o! as G)!(b);
      total := total + (b.o! as G)!(b);
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_object_view_10254,
           field_displaced_by_the_closure_it_runs_under_a_bang_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_bang_callee_displaces_the_field), "61800\n");
}

// A STRING displacing the function value a counted field holds: the string
// store (lowerObjectStringFieldStore) gave back a displaced box but not a
// displaced function value, so every closure the string overwrote leaked.
// RED on d7f43e310: leak (600 allocations).
static const char* k_string_displaces_kept_fnval = R"BZL(
module M;
import System;
type Fn := () -> int;
public class Box
  public o: Object;
  public constructor() this.o := "s"; end constructor;
end Box;
public class Program
  public static method Mk(n: int): Fn return lambda() => n; end Mk;
  public static method Main(): int
    var total := 0;
    var b := new Box();
    for var i in 0 ..< 200 do
      b.o := Mk(i);
      total := total + (b.o as Fn)!();
      b.o := "s";
    end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
)BZL";

BEZEL_TEST(codegen_uniform_plus_one_object_view_10254,
           string_store_releases_the_function_value_it_displaces_spec_28_9_v0_361) {
    BEZEL_EXPECT_EQ(runOut(k_string_displaces_kept_fnval), "19900\n");
}
