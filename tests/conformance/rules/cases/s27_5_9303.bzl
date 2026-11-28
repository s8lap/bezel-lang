//! case: s27_5_9303
//! doc: spec
//! section: 27.5
//! title: a virtual override that replaces a field lambda leaves the caller's captured local readable
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9855 review (r43-rev-c272-9855, probe n2_override_in_subclass). Use(n) writes
//!   the captured local x (x := n + 1), forms F as a lambda over x, lets the override SubBox.Hook,
//!   reached by a virtual call replace F, then writes x once more and returns it. x is one variable that
//!   frame and closure share, so Use returns n + 2 whatever F is replaced by. Over j in 0..199 with n = j
//!   mod 4 the 200 results sum to 200 * 2 + 50 * (0+1+2+3) = 700. On the pre-fix compiler the replaced
//!   env freed the cell the frame still reads, and the printed total was garbage.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;

  public virtual method Hook()
  end Hook;

  public method Use(n: int, o: Box): int
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    Hook();
    x := x + 1;
    return x;
  end Use;
end Box;

public class SubBox: Box
  public override method Hook()
    F := lambda() => 7;
  end Hook;
end SubBox;

public class Program
  public static method Main(): int
    var total := 0;
    using var b := new SubBox();
    using var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c);
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
