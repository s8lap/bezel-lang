//! case: s7_7_6101
//! doc: spec
//! section: 7.7
//! title: a non-null left operand of ?? skips a throwing right operand
//! rule: when the left is non-null the right operand expression does not run at all, and none of
//!   its calls, allocations, side effects, or faults occur
//! cites: 7.7, 17.12
//! expect: run
//! stdout: v
//! notes: Pins the binary-form twin of #8594.
module Conf;
public class Program
  public static method Main()
    var s: string? := "v";
    var t := s ?? throw new InvalidOperationException("no");
    Console.WriteLine(t);
  end Main;
end Program;
