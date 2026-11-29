//! case: s19_3_9102
//! doc: spec
//! section: 19.3
//! title: a parenthesised range lower bound that stores a field lambda keeps the frame's captured variable
//! rule: A range pattern's bounds are read at the scrutinee's type
//! cites: 19.3, 27.5, 28.9
//! expect: run
//! stdout: 700
//! notes: Harvested from the #9886 review (r43-rev-c295-9886, probe p05b_range_lo_paren). The corresponding
//!   gtest rows cover only the upper bound. Trace: Use(n) sets x = n+1, forms F capturing x, evaluates the
//!   pattern operand (which may overwrite F), leaves x unchanged (t * 0), and returns n+2; over j mod 4 the
//!   sum is 50*(2+3+4+5) = 700.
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
    var t := (case x of (Lim()) .. 1000 => 1, _ => 0); x := x + t * 0;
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
