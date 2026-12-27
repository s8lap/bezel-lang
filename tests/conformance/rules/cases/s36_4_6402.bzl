//! case: s36_4_6402
//! doc: spec
//! section: 36.4
//! title: the result of a fluent builder call is the builder it was called on
//! rule: Any call — instance, static, or extension method, or a function-value invocation
//! cites: 36.4, 36.5
//! expect: run
//! output: 2
//!   3
module Conf;
import System.Text;

public class Program
  public static method Main()
    using var made := new StringBuilder("ab");
    Console.WriteLine(made.Length);
    var same := made.Append("d");
    Console.WriteLine(made.Length);
  end Main;
end Program;
