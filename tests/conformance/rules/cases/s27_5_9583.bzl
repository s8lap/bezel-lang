//! case: s27_5_9583
//! doc: spec
//! section: 27.5
//! title: a closure local declared in a case arm, captured by another lambda, is returned by name
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 1150
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe a06b). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: n = 0 and 2 take the
//!   default arm and return n + 5 (5, 7); n = 1 returns r = n + 1 = 2; n = 3 returns the
//!   literal lambda 9: 5 + 2 + 7 + 9 = 23 per cycle, 50 cycles: 1150.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    case n of
      1 => do var r := lambda() => n + 1; var w := lambda() => r() + 100; var a := w(); return r; end,
      3 => do var r := lambda() => n + 1; var w := lambda() => r() + 100; var a := w(); return lambda() => 9; end,
      _ => do var r := lambda() => n + 5; return r; end
    end case;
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
