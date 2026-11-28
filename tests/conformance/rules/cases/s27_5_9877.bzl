//! case: s27_5_9877
//! doc: spec
//! section: 27.5
//! title: a string captured inside a try whose body throws after the capture stays readable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 1200
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r6_try_throw_after_site). n = j
//!   mod 2; s has 3 characters. n = 0: the loop does not run, x = 0, the closure yields 3. n =
//!   1: i = 0, the closure adds 3 + 0 = 3 (x = 3), then the throw reaches the catch, x = 3 + 3
//!   = 6, the closure yields 6 + 3 = 9. 100*3 + 100*9 = 1200.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var s := "ab" + n.ToString();
    var x := 0;
    try
      for var i in 0 ..< n do
        var w := lambda() => s.Length + i;
        x := x + w();
        if i = 0 then throw new Exception("x"); end if;
      end for;
    catch
      Exception => do x := x + 3; end,
    end try;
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
