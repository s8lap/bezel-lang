//! case: s27_5_9897
//! doc: spec
//! section: 27.5
//! title: a string initialised from another string local and captured in a loop stays readable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 1500
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r14_borrow_init). s = bs =
//!   "hello" has 5 characters. n = j mod 2: n = 0: no loop iteration, the closure yields 0 + 5
//!   = 5. n = 1: i = 0 adds 5 + 0 = 5, the closure yields 5 + 5 = 10. 100*5 + 100*10 = 1500.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var bs := "hello";
    var s := bs;
    var x := 0;
    for var i in 0 ..< n do
      var w := lambda() => s.Length + i;
      x := x + w();
    end for;
    return lambda() => x + s.Length;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 2);
      total := total + f();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
