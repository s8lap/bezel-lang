//! case: s27_6_9979
//! doc: spec
//! section: 27.6
//! title: a bound reference to ToString of a built-in exception calls it
//! rule: Method references work for static methods, instance methods (the instance is captured at
//!   formation
//! cites: 27.6, 31.4
//! expect: run
//! output: True
//! issue: 10910
module Conf;

public class Program
  public static method Main(): int
    using var e := new InvalidOperationException("m");
    var f: () -> string := e.ToString;
    Console.WriteLine(f().Length > 0);
    return 0;
  end Main;
end Program;
