//! case: s39_2_6421
//! doc: spec
//! section: 39.2
//! title: an element kept from a finished loop is read after its array is overwritten
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 29.2, 39.2
//! expect: reject
//! diagnostic: consume
//! issue: 5698
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;

public class Program
  static method Last(other: R): int
    var items: [2 owned]R := [new R(1), new R(2)];
    var best: R := other;
    for var item in items do
      best := item;
    end;
    items := [new R(3), new R(4)];
    return best.N;
  end Last;

  public static method Main()
    using var other := new R(9);
    Console.WriteLine(Last(other));
  end Main;
end Program;
