//! case: s27_5_9586
//! doc: spec
//! section: 27.5
//! title: a closure local returned by name after a capturer that returns it was called stays
//!   callable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 750
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe a18). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: n = 0..2 return r: 1, 2,
//!   3; n = 3 returns the literal lambda: 9. Sum 15 per cycle, 50 cycles: 750.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r;
    var g := w();
    var a := g();
    if n = 3 then
      return lambda() => 9;
    end if;
    return r;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Program.Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
