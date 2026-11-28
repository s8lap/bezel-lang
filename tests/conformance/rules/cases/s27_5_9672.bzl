//! case: s27_5_9672
//! doc: spec
//! section: 27.5
//! title: an async method rebinding a lambda local by out after a branch loop returns the right sum
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 22.3, 28.9, 30.1
//! expect: run
//! stdout: 1000
//! issue: 9745
//! notes: Harvested from the #9745 review (r43-rev-c204rb-9745, probe q03_async_branch_loop_out_overwrite). r
//!   reads n + 1. For even n the loop forms two lambdas into g and the field, none of which is called.
//!   After the await (1) Put(out g, n) rebinds g to a lambda returning n, so the result is (n + 1) + n +
//!   1 = 2n + 2: 2, 4, 6, 8 for n = 0..3, 20 per four passes; times 50 = 1000. Totals are the sum over j
//!   in 0..199 (50 passes of each n = j mod 4). Pins the observable half (stdout, no use-after-free or
//!   abort); leak bounds are residue and not asserted.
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
    var g := lambda() => 0;
    if n mod 2 = 0 then
      for var i in 0 ..< 2 do
        g := lambda() => r() + i;
        h.F := g;
      end for;
    end if;
    var t := await Tick();
    Put(out g, n);
    h.F := lambda() => 0;
    return r() + g() + t;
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
