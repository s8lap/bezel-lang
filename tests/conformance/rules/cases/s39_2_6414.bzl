//! case: s39_2_6414
//! doc: spec
//! section: 39.2
//! title: an inline array may be replaced inside its own loop on a path that leaves the loop
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 15.3, 29.2
//! expect: run
//! output: 1
//!   3
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    var a: [2 owned]R := [new R(1), new R(2)];
    for var item in a do
      Console.WriteLine(item.N);
      if item.N = 1 then
        a := [new R(3), new R(4)];
        break;
      end;
    end;
    Console.WriteLine(a[0].N);
  end Main;
end Program;
