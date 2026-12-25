//! case: s15_1_6402
//! doc: spec
//! section: 15.1
//! title: a literal with too many elements at a comparison is a compile error
//! rule: The list must contain exactly N elements; mismatch is a compile error.
//! cites: 15.1, 15.4
//! expect: reject
//! diagnostic: exactly
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program g08 - the too-many twin of s15_1_6401. The literal's target type
//!   is [3]int, taken from the inline-array operand of the comparison, so the
//!   list must hold exactly three elements; four is a mismatch and a compile
//!   error.
module Conf;

public class Program
  public static method Main()
    var x: [3]int := [1, 2, 3];
    Console.WriteLine(x = [1, 2, 3, 4]);
  end Main;
end Program;
