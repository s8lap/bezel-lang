//! case: s27_5_9535
//! doc: spec
//! section: 27.5
//! title: a stored closure over a closure local sees that local's later reassignment
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 700
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r17; use-after-free on the pre-fix base). h.F holds the first v, whose body calls w; w is a captured
//!   variable shared with the enclosing body, so after `w := lambda() => 0` the first v returns 0 + 1 = 1 (the sharing the rule states). x = (n+1) + 1 + 0 + 0 = n + 2:
//!   2, 3, 4, 5. 50 x 14 = 700.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var h := new Holder();
    var w := lambda() => r() + 1;
    var v := lambda() => w() + 1;
    h.F := v;
    v := lambda() => 0;
    w := lambda() => 0;
    var x := r() + h.F() + v() + w();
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
