//! case: s27_5_9306
//! doc: spec
//! section: 27.5
//! title: a destructor that replaces a field lambda leaves the captured local readable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9855 review (r43-rev-c272-9855, probe o3_destructor_param_discard_opaque).
//!   Use(n) writes the captured local x (x := n + 1), forms F as a lambda over x, lets the destructor of
//!   K, which the discard of the owned parameter k runs replace F, then writes x once more and returns
//!   it. x is one variable that frame and closure share, so Use returns n + 2 whatever F is replaced by.
//!   Over j in 0..199 with n = j mod 4 the 200 results sum to 200 * 2 + 50 * (0+1+2+3) = 700. On the
//!   pre-fix compiler the replaced env freed the cell the frame still reads, and the printed total was
//!   garbage.
module Conf;

public class K
  public tgt: Box;

  public constructor(t: Box)
    tgt := t;
  end constructor;

  destructor
    tgt.F := lambda() => 7;
  end destructor;
end K;

public class Box
  public F: () -> int := lambda() => 0;

  public method Use(n: int, o: Box, owned k: K): int
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    var a := F();
    _ := k;
    x := x + 1;
    return x + a - a;
  end Use;
end Box;

public class Program
  public static method Main(): int
    var total := 0;
    using var b := new Box();
    using var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c, new K(b));
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
