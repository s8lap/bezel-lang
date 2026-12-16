//! case: s16_1_6101
//! doc: spec
//! section: 16.1
//! title: a range literal with plain int endpoints slices an inclusive window
//! rule: `a..b` is inclusive on both ends; `a..<b` is inclusive on the lower bound, exclusive on
//!   the upper.
//! cites: 16.1
//! expect: run
//! stdout: 3
//! notes: Admitting twin of the #9440 rejection.
module Conf;
public class Program
  public static method Main()
    var a := new Array<int>();
    a.Add(1);
    a.Add(2);
    a.Add(3);
    using var sl := a.Slice(0..2);
    Console.WriteLine(sl.Count);
  end Main;
end Program;
