//! case: s39_2_6418
//! doc: spec
//! section: 39.2
//! title: an owning inline array may not be replaced while its loop variable is read after the loop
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
  public static method Main()
    var items: [2 owned]R := [new R(1), new R(2)];
    for var item in items do
      items := [new R(3), new R(4)];
      Console.WriteLine(item.N);
      break;
    end;
  end Main;
end Program;
