//! case: s22_5_7901
//! doc: spec
//! section: 22.5
//! title: an omitted inline-array default is materialized per call at the parameter declared type
//! rule: The expression is re-evaluated every time a caller omits the parameter
//! cites: 22.5, 15.4, 15.1
//! expect: run
//! output: e0=1 e2=3
//!   r=13
module Conf;

public class Program
  public static method AW(n: int, xs: [3]int := [1, 2, 3]): int
    Console.WriteLine($"e0={xs[0]} e2={xs[2]}");
    return xs.Length + n;
  end AW;

  public static method Main(): int
    Console.WriteLine($"r={AW(10)}");
    return 0;
  end Main;
end Program;
