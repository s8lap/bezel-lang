//! case: s7_7_6106
//! doc: spec
//! section: 7.7
//! title: the null literal as left operand of ?? yields a nullable right operand
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7
//! expect: run
//! output: 7
//!   0
//! notes: Pins #9575: a null-literal left joins one arm.
module Conf;
public class Program
  public static method Main()
    var maybe: int? := 7;
    var x: int? := null ?? maybe;
    Console.WriteLine(x ?? 0);
    var none: int? := null;
    var y: int? := null ?? none;
    Console.WriteLine(y ?? 0);
  end Main;
end Program;
