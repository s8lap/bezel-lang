//! case: s39_2_6404
//! doc: spec
//! section: 39.2
//! title: a query that a loop body declares ends with its iteration
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 39.4
//! expect: run
//! output: 2
//!   2
//!   2
//!   3
module Conf;

import System.Collections.Linq;


public class Program
  public static method Main()
    var numbers: Array<int> := [1, 2, 3];
    for var i in 0..<3 do
      do
        using var large := numbers.Where(lambda(n: int) => n > 1);
        Console.WriteLine(large.Count());
      end;
      var next: Array<int> := [i, i + 5, i + 6];
      numbers := move next;
    end;
    Console.WriteLine(numbers.Count);
  end Main;
end Program;
