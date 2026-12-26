//! case: s39_2_6413
//! doc: spec
//! section: 39.2
//! title: a borrow that a loop hands to a local of an outer closure stays live
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 39.3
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
    var a := new R(1);
    var outer: R? := null;
    var show := lambda() => outer!.N;
    for var i in 2..4 do
      var b := a;
      outer := b;
      a := new R(i);
    end;
    Console.WriteLine(show());
  end Main;
end Program;
