//! case: s27_5_9531
//! doc: spec
//! section: 27.5
//! title: a closure stored in a field and then reassigned in a loop still reads its captured closure local
//! rule: Captured variables are heap-allocated in a closure object
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1400
//! issue: 9736
//! notes: Harvested from the #9736 review (probe r01; refcount over-release abort on the pre-fix base). r = n + 1. The loop stores a closure over
//!   r and the iteration's fresh i, so the surviving h.F (i = 2) returns n + 3, x = n + 1, and the result is 2n + 4: 4, 6, 8, 10 for n = 0..3.
//!   50 x (4+6+8+10) = 1400.
module Conf;

public class Holder
  public F: () -> int := lambda() => 0;
end Holder;

public class Program
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var h := new Holder();
    for var i in 0 ..< 3 do
      h.F := lambda() => r() + i;
    end for;
    var x := r();
    var g := h.F;
    return lambda() => x + g();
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
