//! case: s27_5_9580
//! doc: spec
//! section: 27.5
//! title: a closure local captured by one lambda and returned by name stays callable (instance
//!   method)
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 1650
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe a21). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: f() is n + 7 for n = 0..2
//!   (7, 8, 9) and 9 for n = 3: 33 per cycle of 4, 50 cycles: 1650.
module Conf;

public class Program
  public K: int := 7;

  public method Use(n: int): () -> int
    var r := lambda() => n + this.K;
    var w := lambda() => r() + 100;
    var a := w();
    if n = 3 then
      return lambda() => 9;
    end if;
    return r;
  end Use;

  public static method Main()
    var total := 0;
    var p := new Program();
    for var j in 0 ..< 200 do
      var f := p.Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
