//! case: s7_7_6104
//! doc: spec
//! section: 7.7
//! title: a null-binding left operand of ?? yields the right operand
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7
//! expect: run
//! stdout: 5
//! notes: Neighbouring spelling of #9575 (binding, not the null literal).
module Conf;
public class Program
  public static method Main()
    var y: int? := null;
    var x: int? := y ?? 5;
    Console.WriteLine(x ?? 0);
  end Main;
end Program;
