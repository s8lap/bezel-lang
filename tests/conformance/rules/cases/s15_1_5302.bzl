//! case: s15_1_5302
//! doc: spec
//! section: 15.1
//! title: a two-element literal passed to a [3]int parameter is rejected
//! rule: The list must contain exactly N elements; mismatch is a compile error.
//! cites: 15.4
//! expect: reject
//! diagnostic: requires exactly
//! issue: 10224
//! notes: The literal binds the parameter type [3]int; 2 elements mismatch.
module Conf;

public class Program
  public static method Take(xs: [3]int): int
    return xs[0];
  end Take;
  public static method Run()
    Console.WriteLine(Take([1, 2]));
  end Run;
end Program;
