//! case: s27_5_9112
//! doc: spec
//! section: 27.5
//! title: a capturer of a capturer appended to an owned array in a try block keeps the returned closure alive
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9, 31.2
//! expect: run
//! stdout: 5700
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, probe
//!   p21_try_scope_capturer_of_capturer_stored). Trace: at n = 1 (50 of the 200 calls) q() = w() + 2 = 104 is
//!   appended to h.A and called once at the end: 50*104 = 5200, plus f() summing to 500, plus h.F() = 0
//!   throughout: 5700.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
  public owned A: Array<() -> int> := new Array<() -> int>();
end Holder;

public class Program
  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    try
      var q := lambda() => w() + 2;
      if n = 1 then
        h.A.Add(q);
      end if;
    catch
      Exception => Console.Write(""),
    end try;
    return r;
  end Use;

  public static method Main()
    var total := 0;
    using var h := new Holder();
    for var j in 0 ..< 200 do
      var f := Program.Use(j mod 4, h);
      total := total + f() + h.F();
    end for;
    for var g in h.A do
      total := total + g();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
