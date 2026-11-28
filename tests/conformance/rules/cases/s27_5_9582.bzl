//! case: s27_5_9582
//! doc: spec
//! section: 27.5
//! title: a closure local capturing a string local and returned by name stays callable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below).
//! cites: 28.9
//! expect: run
//! stdout: 550
//! issue: 9718
//! notes: Harvested from the #9718 review (r43-rev-c191ff-9718, probe a23). A closure local that
//!   another lambda captured is returned by name; the returned function value must stay
//!   callable after the frame is gone, since the captured variables live in the closure
//!   object. j mod 4 picks n in 0..3, 50 passes each. Hand trace: s is "v0" .. "v3", 2
//!   characters; f() is n + 2 for n = 0..2 (2, 3, 4) and s.Length = 2 for n = 3: 11 per
//!   cycle, 50 cycles: 550.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var s := $"v{n}";
    var r := lambda() => n + s.Length;
    var w := lambda() => r() + s.Length + 100;
    var a := w();
    if n = 3 then
      return lambda() => s.Length;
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
