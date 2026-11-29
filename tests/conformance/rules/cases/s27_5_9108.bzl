//! case: s27_5_9108
//! doc: spec
//! section: 27.5
//! title: a lambda stored into a field through a chain of three capturers keeps the returned closure alive
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 21196
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, probe p03_depth3_field). Trace: r() = n+1, w()
//!   = r()+100, w2() = w()+1, w3() = w2()+1, so the stored w3() = n+103 = 104 at n = 1. The returned r sums
//!   to 50*(1+2+3+4) = 500 over the 200 calls; h.F() is the initial 0 at j = 0 and 104 at every later call:
//!   500 + 199*104 = 21196. The frame returns the closure local r by name while an alias chain of capturers
//!   of r is stored.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var w2 := lambda() => w() + 1;
    var w3 := lambda() => w2() + 1;
    if n = 1 then
      h.F := w3;
    end if;
    return r;
  end Use;

  public static method Main()
    var total := 0;
    using var h := new Holder();
    for var j in 0 ..< 200 do
      var f := Program.Use(j mod 4, h);
      total := total + f() + h.F();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
