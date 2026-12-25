//! case: s15_1_2_6602
//! doc: spec
//! section: 15.1.2
//! title: the same equality, read at a while condition
//! rule: Two inline-array values of the same type are equal iff their
//!   elements are pairwise equal under the element type's
//!   equality. Inline arrays follow record-equality discipline:
//!   structural equality grounded in element equality, with no
//!   special cases.
//! cites: 15.1.2, 15.1
//! expect: run
//! stdout: 1
module Conf;
// trace: The same equality read at a while condition: the first test is true, so the body runs once and t is 1.

public class Program
  public static method Main()
    var v: [2]string := ["alpha", "beta"];
    var s := "alpha";
    var t := 0;
    while v = [s, "beta"] do
      t := t + 1;
      v[0] := "n";
    end while;
    Console.WriteLine(t);
  end Main;
end Program;
