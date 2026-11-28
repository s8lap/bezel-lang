//! case: s27_5_9874
//! doc: spec
//! section: 27.5
//! title: a string local captured by a lambda in a loop of n*5 passes stays readable by the returned closure
//! rule: Captured variables are heap-allocated in a closure object, a `ref` or `out` parameter
//!   excepted (below). Modifications to a captured variable inside the lambda are visible
//!   outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! output: 7225
//! notes: Harvested from the #9824 review (r43-rev-c259-9824, probe r3_many_iter). n = j mod 3. s =
//!   "ab" + n has 3 characters. x sums s.Length + i over i = 0 ..< 5n, so x = 15n +
//!   (5n)(5n-1)/2: 0, 25, 75 for n = 0, 1, 2. The returned closure yields x + 3 = 3, 28, 78. j
//!   in 0..199 gives n = 0 sixty-seven times, n = 1 sixty-seven times, n = 2 sixty-six times:
//!   67*3 + 67*28 + 66*78 = 7225. The leak this fix closes is not observable from stdout; the
//!   case pins the value.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var s := "ab" + n.ToString();
    var x := 0;
    for var i in 0 ..< n * 5 do
      var w := lambda() => s.Length + i;
      x := x + w();
    end for;
    return lambda() => x + s.Length;
  end Use;

  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 3);
      total := total + f();
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
