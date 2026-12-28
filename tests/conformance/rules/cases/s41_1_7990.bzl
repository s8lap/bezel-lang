//! case: s41_1_7990
//! doc: spec
//! section: 41.1
//! title: a bound copy of a fresh array of arrays is rejected
//! rule: what is read from an unbound borrowing-family temporary, directly, through a span or a
//!   `Keys` or `Values` view over it, or through one of its elements, is sourced at the
//!   temporary where both of these hold
//! cites: 41.1, 15.4
//! expect: reject
//! diagnostic: temporary
//! issue: 11624
module Conf;

public class Program
  static method Rows(): owned Array<Array<int>> => [[1, 2], [3]];

  public static method Main()
    using var a := Rows().ToArray();
    Console.WriteLine(a[0].Count);
  end Main;
end Program;
