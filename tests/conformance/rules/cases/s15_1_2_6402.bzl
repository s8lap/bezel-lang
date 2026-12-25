//! case: s15_1_2_6402
//! doc: spec
//! section: 15.1.2
//! title: an inline array equals an equal literal written as the left operand
//! rule: Two inline-array values of the same type are equal iff their elements
//!   are pairwise equal under the element type's equality.
//! cites: 15.1.2, 15.4
//! expect: run
//! stdout: True
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program g02 - the left-hand twin of s15_1_2_6401. The literal takes its
//!   target type from the inline-array operand of the comparison, and the
//!   elements 1, 2 and 3 are pairwise equal under int's equality, so the
//!   comparison is true.
module Conf;

public class Program
  public static method Main()
    var x: [3]int := [1, 2, 3];
    Console.WriteLine([1, 2, 3] = x);
  end Main;
end Program;
