//! case: s27_5_9534
//! doc: spec
//! section: 27.5
//! title: a closure local declared in a loop body is captured per iteration and survives the field overwrite
//! rule: For `for` loop variables, each iteration produces a fresh binding.
//! cites: 27.5, 28.9
//! expect: run
//! output: 3600
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r12; use-after-free on the pre-fix base). Per iteration i, r() = n + i, so h.F() adds n+i+1 and r() adds n+i:
//!   2n + 2i + 1. Over i = 0..2 that is 6n + 9: 9, 15, 21, 27. 50 x 72 = 3600.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int): () -> int
    var h := new Holder();
    var x := 0;
    for var i in 0 ..< 3 do
      var r := lambda() => n + i;
      h.F := lambda() => r() + 1;
      x := x + h.F();
      h.F := lambda() => 0;
      x := x + r();
    end for;
    return lambda() => x;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
