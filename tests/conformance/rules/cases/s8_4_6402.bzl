//! case: s8_4_6402
//! doc: spec
//! section: 8.4
//! title: an inline array holding null in a slot differs from one holding a value
//! rule: `a = b` invokes `a.Equals(b)`, with a null-safe wrapper: `null = null` is
//!   `true`; `null = nonNull` and `nonNull = null` are `false`.
//! cites: 8.4, 15.1.2, 7.2
//! expect: run
//! stdout: False
//! notes: Harvested from the rev-m63 (rvm-11361-pre) review's harvest list,
//!   program g18 - the false twin of s8_4_6401. §15.1.2 compares the two
//!   inline arrays element by element under the element type's equality, and
//!   the element type is int?, whose equality is §8.4's null-safe wrapper:
//!   null = nonNull is false, so the first pair of elements differs and the
//!   comparison is false.
module Conf;

public class Program
  public static method Main()
    var a: [2]int? := [null, 1];
    Console.WriteLine(a = [2, 1]);
  end Main;
end Program;
