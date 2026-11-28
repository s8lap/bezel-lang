//! case: s27_5_9581
//! doc: spec
//! section: 27.5
//! title: a closure local captured by one lambda and returned by name stays callable (generic
//!   method)
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 1500
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe a22). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: f() and g() agree: n + 1
//!   for n = 0..2 (1, 2, 3) and 9 for n = 3: 15 each, 30 per cycle, 50 cycles: 1500.
module Conf;

public class Program
  public static method Use<T>(n: int, x: T): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var a := w();
    if n = 3 then
      return lambda() => 9;
    end if;
    return r;
  end Use;

  public static method Main()
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Program.Use<int>(j mod 4, j);
      var g := Program.Use<string>(j mod 4, "s");
      total := total + f() + g();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
