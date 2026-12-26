//! case: s39_2_6401
//! doc: spec
//! section: 39.2
//! title: an alias of a collection that a loop body declares ends with its iteration
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of it
//! cites: 39.2
//! expect: run
//! output: 1
//!   2
//!   2
//!   1
module Conf;

public class Program
  public static method Main()
    var level := new Array<int>();
    level.Add(1);
    for var i in 0..<3 do
      var current := level;
      Console.WriteLine(current[0]);
      var next := new Array<int>();
      next.Add(2);
      level := move next;
    end;
    Console.WriteLine(level.Count);
  end Main;
end Program;
