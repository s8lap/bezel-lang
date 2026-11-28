//! case: s27_5_9585
//! doc: spec
//! section: 27.5
//! title: a closure local returned from a try body, or its capturer from a catch arm, stays
//!   callable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 5500
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe a09b). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: n = 0, 1, 3 return r: 1,
//!   2, 4; n = 2 throws and the catch arm returns w, which is r() + 100 = 3 + 100 = 103. Sum
//!   110 per cycle, 50 cycles: 5500.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 100;
    var a := w();
    try
      if n = 2 then
        throw new InvalidOperationException("x");
      end if;
      return r;
    catch
      InvalidOperationException => do return w; end
    finally
      a := a + 1;
    end try;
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
