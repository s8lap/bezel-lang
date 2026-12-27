//! case: s37_3_6407
//! doc: spec
//! section: 37.3
//! title: a fluent chain over a new builder is usable within its statement, and over a named one after it
//! rule: The chain is usable within its full expression only
//! cites: 36.4, 37.3, 37.6
//! expect: run
//! output: ax
//!   3
//! issue: 7627
module Conf;
import System.Text;

public class Program
  public static method Main()
    Console.WriteLine(new StringBuilder("a").Append("x").ToString());
    using var root := new StringBuilder("a");
    var text := root.Append("x").Append("y");
    Console.WriteLine(text.Length);
  end Main;
end Program;
