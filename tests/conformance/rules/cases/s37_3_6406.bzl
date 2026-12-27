//! case: s37_3_6406
//! doc: spec
//! section: 37.3
//! title: a fluent chain over a new builder may not be bound to a variable
//! rule: bound to a `var`, stored, returned, or passed to an `owned` parameter it is rejected as a
//!   borrow of a temporary
//! cites: 36.4, 37.3, 37.6
//! expect: reject
//! diagnostic: temporary
//! issue: 7627
module Conf;
import System.Text;

public class Program
  public static method Main()
    var text := new StringBuilder("a").Append("x");
    Console.WriteLine(text.Length);
  end Main;
end Program;
