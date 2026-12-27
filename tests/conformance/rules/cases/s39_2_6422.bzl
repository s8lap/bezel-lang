//! case: s39_2_6422
//! doc: spec
//! section: 39.2
//! title: an array is overwritten after every path gave the holder another value
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 29.2, 39.2
//! expect: run
//! output: 9
//!   9
//! issue: 5698
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;

public class Program
  static method Last(other: R, c: bool): int
    var items: [2 owned]R := [new R(1), new R(2)];
    var best: R := other;
    for var item in items do
      best := item;
      if c then
        best := other;
      else
        best := other;
      end;
    end;
    items := [new R(3), new R(4)];
    return best.N;
  end Last;

  public static method Main()
    using var other := new R(9);
    Console.WriteLine(Last(other, true));
    Console.WriteLine(Last(other, false));
  end Main;
end Program;
