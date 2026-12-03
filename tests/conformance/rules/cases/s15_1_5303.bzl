//! case: s15_1_5303
//! doc: spec
//! section: 15.1
//! title: returning a four-element literal from a [3]int method is rejected
//! rule: The list must contain exactly N elements; mismatch is a compile error.
//! cites: 15.4
//! expect: reject
//! diagnostic: requires exactly
//! issue: 10224
//! notes: The return position supplies the target [3]int; 4 elements mismatch.
module Conf;

public class Program
  public static method Make(): [3]int
    return [1, 2, 3, 4];
  end Make;
  public static method Run()
    Console.WriteLine(Make()[0]);
  end Run;
end Program;
