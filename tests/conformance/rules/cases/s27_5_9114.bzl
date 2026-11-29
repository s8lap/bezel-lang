//! case: s27_5_9114
//! doc: spec
//! section: 27.5
//! title: an alias of a capturer passed to a call-bounded parameter and never stored is only called
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 500
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, control o06_alias_to_callbounded), a base-green
//!   boundary control for the widened capturer rule: the alias is only called inside Call, so the program
//!   computes plain arithmetic. Trace: x = w2() = r() + 100 is never 0, h.F stays 0, and f() sums to 500.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Call(g: () -> int): int => g();

  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var w2 := w;
    var x := Program.Call(w2);
    if x = 0 then
      h.F := lambda() => 5;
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
