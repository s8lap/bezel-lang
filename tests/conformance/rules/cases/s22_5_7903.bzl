//! case: s22_5_7903
//! doc: spec
//! section: 22.5
//! title: a named argument may skip an inline-array defaulted parameter, which is still materialized
//! rule: The expression is re-evaluated every time a caller omits the parameter
//! cites: 22.5, 15.4
//! expect: run
//! output: n=10 e0=1 e2=3 k=7
//!   n=2 e0=1 e2=3 k=5
module Conf;

public class Program
  public static method AW(n: int, xs: [3]int := [1, 2, 3], k: int := 5): int
    Console.WriteLine($"n={n} e0={xs[0]} e2={xs[2]} k={k}");
    return n;
  end AW;

  public static method Main(): int
    var r := AW(10, k := 7);
    var s := AW(n := 2);
    return r + s - 12;
  end Main;
end Program;
