//! case: s27_5_9671
//! doc: spec
//! section: 27.5
//! title: an async method overwriting a local holder's lambda across an await returns the right sum
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! stdout: 850
//! issue: 9745
//! notes: Harvested from the #9745 review (r43-rev-c204rb-9745, probe
//!   q02_async_local_holder_taken_branch_overwrite). r reads n + 1. For n > 1 the holder k first stores a
//!   lambda over r, then across the await (1) overwrites it with a lambda returning n and a = n + 1.
//!   Result r() + a: n = 0 gives 1, n = 1 gives 2, n = 2 gives 3 + 3 = 6, n = 3 gives 4 + 4 = 8. Per four
//!   passes 17; times 50 = 850. Totals are the sum over j in 0..199 (50 passes of each n = j mod 4). Pins
//!   the observable half (stdout, no use-after-free or abort); leak bounds are residue and not asserted.
module Conf;
public class Holder
  public F: () -> int := lambda() => 0;
  public S: () -> string := lambda() => "";
end Holder;
public class Program
  public static async method Tick(): Task<int>
    return 1;
  end Tick;
  public static method Put(out g: () -> int, n: int)
    g := lambda() => n;
  end Put;
  public static async method Use(n: int, h: Holder): Task<int>
    var r := lambda() => n + 1;
    var k := new Holder();
    var a := 0;
    if n > 1 then
      k.F := lambda() => r() + 10;
      var t0 := await Tick();
      k.F := lambda() => n;
      a := k.F() + t0;
    end if;
    return r() + a;
  end Use;
  public static method Main(): int
    var total := 0;
    var h := new Holder();
    for var j in 0 ..< 200 do
      total := total + Use(j mod 4, h).Result;
    end for;
    Console.WriteLine($"{total}");
    return 0;
  end Main;
end Program;
