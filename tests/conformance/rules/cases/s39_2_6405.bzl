//! case: s39_2_6405
//! doc: spec
//! section: 39.2
//! title: an inline array of borrows that a loop body declares ends with its iteration
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 15.1.2
//! expect: run
//! output: 1
//!   10
//!   11
//!   12
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    var current := new R(1);
    for var i in 0..<3 do
      var pair: [2]R := [current, current];
      Console.WriteLine(pair[1].N);
      current := new R(10 + i);
    end;
    Console.WriteLine(current.N);
  end Main;
end Program;
