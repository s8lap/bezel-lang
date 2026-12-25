//! case: s15_1_2_6401
//! doc: spec
//! section: 15.1.2
//! title: an inline array equals an equal literal written as the right operand
//! rule: Two inline-array values of the same type are equal iff their elements
//!   are pairwise equal under the element type's equality.
//! cites: 15.1.2, 15.4
//! expect: run
//! stdout: True
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program g01. The literal takes its target type from the inline-array
//!   operand of the comparison: §15.1.2 defines the comparison over two
//!   inline-array values of the same type, so the literal on the right is an
//!   inline-array value of that type. The elements 1, 2 and 3 are pairwise
//!   equal under int's equality, so the comparison is true.
module Conf;

public class Program
  public static method Main()
    var x: [3]int := [1, 2, 3];
    Console.WriteLine(x = [1, 2, 3]);
  end Main;
end Program;
