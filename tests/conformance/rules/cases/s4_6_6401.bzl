//! case: s4_6_6401
//! doc: spec
//! section: 4.6
//! title: inline arrays of equal strings compare equal by code-point sequence
//! rule: `s = t` and `s <> t` compare by code-point sequence. O(min(|s|, |t|)).
//! cites: 4.6, 15.1.2
//! expect: run
//! stdout: True
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program g10. §15.1.2 compares the two inline arrays element by element
//!   under the element type's equality, and string's equality is content
//!   equality by code-point sequence, so "ab" equals "ab" and "bar" equals
//!   "bar" and the comparison is true.
module Conf;

public class Program
  public static method Main()
    var a: [2]string := ["foo", "bar"];
    Console.WriteLine(a = ["foo", "bar"]);
  end Main;
end Program;
