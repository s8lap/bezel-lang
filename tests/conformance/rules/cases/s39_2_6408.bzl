//! case: s39_2_6408
//! doc: spec
//! section: 39.2
//! title: a record that outlives the loop body carries the borrow past the reassignment of its
//!   source
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 39.1
//! expect: reject
//! diagnostic: consume
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;
public record View(Item: R);

public class Program
  public static method Main()
    var current := new R(1);
    var last: View? := null;
    for var i in 2..4 do
      var item := current;
      last := new View(item);
      current := new R(i);
    end;
    Console.WriteLine(last!.Item.N);
  end Main;
end Program;
