//! case: s27_5_9670
//! doc: spec
//! section: 27.5
//! title: an async method overwriting a field's escaping lambda after a taken branch returns the right sum
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! stdout: 2200
//! issue: 9745
//! notes: Harvested from the #9745 review (r43-rev-c204rb-9745, probe
//!   q01_async_taken_branch_early_return_overwrite). The lambda r reads n + 1. n = 0 returns 5 before any
//!   capture. Otherwise a = 0, and for n > 1 the field lambda gives a = (n + 1) + 10. After the await
//!   (Tick returns 1) the field is overwritten with a lambda returning n, and the result is (n + 1) + a +
//!   1: n = 1 gives 3, n = 2 gives 3 + 13 + 1 = 17, n = 3 gives 4 + 14 + 1 = 19. Per four passes 5 + 3 +
//!   17 + 19 = 44; times 50 = 2200. Totals are the sum over j in 0..199 (50 passes of each n = j mod 4).
//!   Pins the observable half (stdout, no use-after-free or abort); leak bounds are residue and not
//!   asserted.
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
    if n = 0 then
      return 5;
    end if;
    var a := 0;
    if n > 1 then
      h.F := lambda() => r() + 10;
      a := h.F();
    end if;
    var t := await Tick();
    h.F := lambda() => n;
    return r() + a + t;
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
