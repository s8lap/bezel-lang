//! case: s15_1_5301
//! doc: spec
//! section: 15.1
//! title: a three-element literal passed to a [3]int parameter is admitted
//! rule: The list must contain exactly N elements; mismatch is a compile error.
//! cites: 15.4
//! expect: run
//! output: 1
//! issue: 10224
//! notes: Admitting twin: exactly N elements.
module Conf;

public class Program
  public static method Take(xs: [3]int): int
    return xs[0];
  end Take;
  public static method Main()
    Console.WriteLine(Take([1, 2, 3]));
  end Main;
end Program;
