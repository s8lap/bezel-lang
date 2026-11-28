//! case: s27_5_9584
//! doc: spec
//! section: 27.5
//! title: a closure local called through a capturer in a loop is returned by name or through a
//!   wrapper
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 5800
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe a03). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: n = 0 returns r: 1; n = 1
//!   returns r: 2; n = 2 returns the literal lambda: 9; n = 3 returns w, which calls r and
//!   adds 100: 4 + 100 = 104. Sum 116 per cycle, 50 cycles: 5800.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var a := 0;
    for var i in 0 ..< 3 do
      a := a + w();
    end for;
    if n = 3 then
      return w;
    end if;
    if n = 2 then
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
