//! case: s7_7_6107
//! doc: spec
//! section: 7.7
//! title: the null literal as left operand of ?? yields a string right operand
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7
//! expect: run
//! stdout: abc
//! notes: Reference-typed twin of the #9575 shapes.
module Conf;
public class Program
  public static method Main()
    var s: string? := null ?? "abc";
    Console.WriteLine(s ?? "none");
  end Main;
end Program;
