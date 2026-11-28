//! case: s27_5_9587
//! doc: spec
//! section: 27.5
//! title: a closure local returned by name after its capturer was reassigned stays callable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 500
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe p05). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: the reassigned w is never
//!   used again; r is returned: n + 1 for n = 0..3 is 1 + 2 + 3 + 4 = 10 per cycle, 50
//!   cycles: 500.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var a := w();
    w := lambda() => 5;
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
