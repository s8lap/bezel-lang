//! case: s27_5_9536
//! doc: spec
//! section: 27.5
//! title: a loop-assigned closure over a string local and the loop variable reads the last binding
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1200
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r23; refcount over-release abort on the pre-fix base). s = "q0".."q3" has length 2; the surviving w
//!   captured i = 2, so w() = 4 and x = 4 + 2 = 6 for every n. 200 x 6 = 1200.
module Conf;

public class Program
  public static method Use(n: int): () -> int
    var s := $"q{n}";
    var w := lambda() => 0;
    for var i in 0 ..< 3 do
      w := lambda() => s.Length + i;
    end for;
    var x := w() + s.Length;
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
