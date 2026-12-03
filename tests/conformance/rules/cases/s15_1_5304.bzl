//! case: s15_1_5304
//! doc: spec
//! section: 15.1
//! title: a two-element field initializer for a [3]int field is rejected
//! rule: The list must contain exactly N elements; mismatch is a compile error.
//! cites: 15.4
//! expect: reject
//! diagnostic: requires exactly
//! issue: 10224
//! notes: The field declaration supplies the target [3]int; 2 elements mismatch.
module Conf;

public class Box
  public xs: [3]int := [1, 2];
end Box;

public class Program
  public static method Run()
    var b := new Box();
    Console.WriteLine(b.xs[0]);
  end Run;
end Program;
