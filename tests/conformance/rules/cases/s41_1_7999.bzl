//! case: s41_1_7999
//! doc: spec
//! section: 41.1
//! title: a copy of a row that is read from a fresh cube is rejected
//! rule: what is read from an unbound borrowing-family temporary, directly, through a span or a
//!   `Keys` or `Values` view over it, or through one of its elements, is sourced at the
//!   temporary where both of these hold
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Cube(): owned Array<Array<Array<int>>> => [[[1, 2], [3]]];

  public static method Main()
    using var a := Cube()[0].ToArray();
    Console.WriteLine(a[0].Count);
  end Main;
end Program;
