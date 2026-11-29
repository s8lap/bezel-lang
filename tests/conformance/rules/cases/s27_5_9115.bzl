//! case: s27_5_9115
//! doc: spec
//! section: 27.5
//! title: fresh capturers passed to a call 50 times per frame and never stored are only called
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 500
//! notes: Harvested from the #9830 review (r43-rev-c294-9830, control o08_fresh_in_loop_callbounded), a
//!   base-green boundary control. Trace: each pass calls lambda() => r() + i through Call and adds the
//!   result, t is positive, h.F stays 0, and f() sums to 500.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Call(g: () -> int): int => g();

  public static method Use(n: int, h: Holder): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var t := 0;
    for var i in 0 ..< 50 do
      t := t + Program.Call(lambda() => r() + i);
    end for;
    if t = 0 then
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
