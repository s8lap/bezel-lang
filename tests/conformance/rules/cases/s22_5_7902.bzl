//! case: s22_5_7902
//! doc: spec
//! section: 22.5
//! title: element expressions of an inline-array default are re-evaluated on every omitting call
//! rule: The expression is re-evaluated every time a caller omits the parameter
//! cites: 22.5, 15.4
//! expect: run
//! output: F
//!   F
//!   20
//!   F
//!   F
//!   20
module Conf;

public class Program
  public static method F(): int
    Console.WriteLine("F");
    return 5;
  end F;

  public static method AW(xs: [3]int := [F(), F() + 1, 9]): int => xs[0] + xs[1] + xs[2];

  public static method Main(): int
    Console.WriteLine($"{AW()}");
    Console.WriteLine($"{AW()}");
    return 0;
  end Main;
end Program;
