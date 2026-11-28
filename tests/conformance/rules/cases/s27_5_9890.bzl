//! case: s27_5_9890
//! doc: spec
//! section: 27.5
//! title: a do-block capturer followed by a returned closure local itself keeps it usable (control)
//! rule: A lambda may reference variables from its enclosing scope. Captured variables are heap-allocated
//!   in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! output: 500
//! notes: Harvested from the #9774 review (r43-rev-c243-9774, probe p01_do_then_return_r). Control (green
//!   before the fix too). Trace: the function returned is r, so f() = n+1 = 1, 2, 3, 4; 50 * 10 =
//!   500. n is j mod 4, each value 50 times.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var x := 0;
    do
      var w := lambda() => r() + 100;
      x := w();
    end;
    return r;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
