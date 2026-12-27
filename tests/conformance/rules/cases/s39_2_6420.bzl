//! case: s39_2_6420
//! doc: spec
//! section: 39.2
//! title: a holder with another value on one path only still keeps the owner borrowed
//! rule: A borrow is live at a consume site when some path from the site reaches a later use
//!   of it
//! cites: 29.2, 39.2
//! expect: reject
//! diagnostic: consume
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  static method Best(other: R, again: bool): int
    var items: [2 owned]R := [new R(1), new R(2)];
    var best: R := other;
    for var item in items do
      if item.N > 1 then
        best := other;
        if again then best := item; end;
        items := [new R(3), new R(4)];
        break;
      end;
      best := item;
    end;
    return best.N;
  end Best;

  public static method Main()
    using var other := new R(9);
    Console.WriteLine(Best(other, true));
  end Main;
end Program;
