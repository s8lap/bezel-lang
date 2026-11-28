//! case: s27_5_9876
//! doc: spec
//! section: 27.5
//! title: a string captured after a try that throws before the capture site stays readable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 1300
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r5_try_throw_before_site). n = j
//!   mod 2; s = "ab" + n has 3 characters. n = 0: the try throws, the catch sets x = 3, the
//!   capture site is skipped (n > 0 is false), the closure yields 3 + 3 = 6. n = 1: no throw, x
//!   = 0, then x = 0 + (3 + 1) = 4, the closure yields 4 + 3 = 7. 100*6 + 100*7 = 1300.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var s := "ab" + n.ToString();
    var x := 0;
    try
      if n = 0 then throw new Exception("x"); end if;
    catch
      Exception => do x := 3; end,
    end try;
    if n > 0 then
      var w := lambda() => s.Length + n;
      x := x + w();
    end if;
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
