//! case: s27_5_9537
//! doc: spec
//! section: 27.5
//! title: a closure local captured inside a lambda body survives the capturer's reassignment
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 3000
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r35; use-after-free on the pre-fix base). Inside run, a = (n+1)+10, then w is reassigned to a closure
//!   returning 0, so run() = a + (n+1) + 0 = 2n + 12: 12, 14, 16, 18. 50 x 60 = 3000.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var run := lambda() => do
      var r := lambda() => n + 1;
      var w := lambda() => r() + 10;
      var a := w();
      w := lambda() => 0;
      return a + r() + w();
    end;
    var x := run();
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
