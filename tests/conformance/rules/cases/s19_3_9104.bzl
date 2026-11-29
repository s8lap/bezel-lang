//! case: s19_3_9104
//! doc: spec
//! section: 19.3
//! title: a second-arm relational operand that stores a field lambda keeps the frame's captured variable
//! rule: Compares the scrutinee against the right-hand operand
//! cites: 19.3, 27.5, 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9886 review (r43-rev-c295-9886, probe p11_second_arm). The first arm's operand
//!   is a constant that fails for every x, so the second arm's operand is the one that runs. Trace: Use(n)
//!   sets x = n+1, forms F capturing x, evaluates the pattern operand (which may overwrite F), leaves x
//!   unchanged (t * 0), and returns n+2; over j mod 4 the sum is 50*(2+3+4+5) = 700.
module Conf;

public class Box
  public F: () -> int := lambda() => 0;

  public method Lim(): int
    F := lambda() => 7;
    return -100;
  end Lim;

  public method Nop(): int
    return -100;
  end Nop;

  public method Use(n: int, o: Box): int
    var x := n;
    x := x + 1;
    F := lambda() => x + 10;
    var t := (case x of < -1000 => 5, > Lim() => 1, _ => 0); x := x + t * 0;
    x := x + 1;
    return x;
  end Use;
end Box;

public class Program
  public static method Main()
    var total := 0;
    var b := new Box();
    var c := new Box();
    for var j in 0 ..< 200 do
      total := total + b.Use(j mod 4, c);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
