//! case: s39_2_6411
//! doc: spec
//! section: 39.2
//! title: an owner that a loop in a returning arm replaces is refused while the loop still reads
//!   its borrow
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2
//! expect: reject
//! diagnostic: consume
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  static method Sum(early: bool): int
    var a := new R(1);
    var s := 0;
    if early then
      var b := a;
      for var i in 2..4 do
        s := s + b.N;
        a := new R(i);
      end;
      return s;
    end;
    return a.N;
  end Sum;

  public static method Main()
    Console.WriteLine(Program.Sum(true));
  end Main;
end Program;
