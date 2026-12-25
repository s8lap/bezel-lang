//! case: s8_4_6401
//! doc: spec
//! section: 8.4
//! title: two inline arrays of nullable ints holding null in the same slot are equal
//! rule: `a = b` invokes `a.Equals(b)`, with a null-safe wrapper: `null = null` is
//!   `true`; `null = nonNull` and `nonNull = null` are `false`.
//! cites: 8.4, 15.1.2, 7.2
//! expect: run
//! stdout: True
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program g17. §15.1.2 compares the two inline arrays element by element
//!   under the element type's equality, and the element type is int?, whose
//!   equality is §8.4's null-safe wrapper: null = null is true and 1 = 1 is
//!   true, so the comparison is true.
module Conf;

public class Program
  public static method Main()
    var a: [2]int? := [null, 1];
    Console.WriteLine(a = [null, 1]);
  end Main;
end Program;
