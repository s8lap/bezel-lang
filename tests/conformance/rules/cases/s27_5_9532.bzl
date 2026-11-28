//! case: s27_5_9532
//! doc: spec
//! section: 27.5
//! title: two closure locals captured by closures stored in a field and overwritten still read
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 8400
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r03; use-after-free on the pre-fix base). a = (n+1)+10, b = (n+2)+20, x = (n+1)+(n+2)+a+b = 4n + 36:
//!   36, 40, 44, 48. 50 x 168 = 8400.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var q := lambda() => n + 2;
    var h := new Holder();
    h.F := lambda() => r() + 10;
    var a := h.F();
    h.F := lambda() => q() + 20;
    var b := h.F();
    h.F := lambda() => 0;
    var x := r() + q() + a + b;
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
