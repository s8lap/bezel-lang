//! case: s27_5_9878
//! doc: spec
//! section: 27.5
//! title: a string captured by a nested lambda that builds its own captured string stays readable
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 1500
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r10_nested_lambda). n = j mod 2;
//!   s = "ab" + n has 3 characters; the inner lambda declares t = "zz" + n (3 characters) and
//!   sums t.Length + i over i in 0 ..< n, then returns a closure yielding y + 3 + 3. n = 0: y =
//!   0, result 6. n = 1: y = 3, result 9. 100*6 + 100*9 = 1500.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var s := "ab" + n.ToString();
    var x := 0;
    var g := lambda() => do
      var t := "zz" + n.ToString();
      var y := 0;
      for var i in 0 ..< n do
        var w := lambda() => t.Length + i;
        y := y + w();
      end for;
      return lambda() => y + t.Length + s.Length;
    end;
    var inner := g();
    return lambda() => inner() + x;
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
