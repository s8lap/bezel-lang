//! case: s27_5_9110
//! doc: spec
//! section: 27.5
//! title: an async method returning a closure local by name keeps it alive while capturers are stored
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9, 30.1
//! expect: run
//! stdout: 26048
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, probe p13_async). Trace: f() sums to 500; at n
//!   = 1 an alias of w is stored in h.F, whose value is r() + 100 = 102, read at every call after the first
//!   (199 calls): 20298; at n = 2 (50 calls) a lambda w() + 2 = 105 is appended to the owned array and called
//!   once at the end: 5250; 500 + 20298 + 5250 = 26048.
module Conf;

import System.Threading.Tasks;

public class Holder
  public F: () -> int := lambda() => 0;
  public owned A: Array<() -> int> := new Array<() -> int>();
end Holder;

public class Program
  public static async method Use(n: int, h: Holder): Task<() -> int>
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    if n = 1 then
      var w2 := w;
      h.F := w2;
    end if;
    if n = 2 then
      h.A.Add(lambda() => w() + 2);
    end if;
    return r;
  end Use;

  public static async method Main(): Task<int>
    var total := 0;
    using var h := new Holder();
    for var j in 0 ..< 200 do
      var f := await Program.Use(j mod 4, h);
      total := total + f() + h.F();
    end for;
    for var g in h.A do
      total := total + g();
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
