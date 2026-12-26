//! case: s39_2_6415
//! doc: spec
//! section: 39.2
//! title: a borrow that every path from the store binds anew is no longer live
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 15.3
//! expect: run
//! output: 3
//!   3
//!   0
//!   1
//!   2
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  static method Swap(c: bool): int
    var a: [2 owned]R := [new R(1), new R(2)];
    var s := a[0];
    if c then
      a := [new R(3), new R(4)];
      s := a[0];
    end;
    return s.N;
  end Swap;

  public static method Main()
    Console.WriteLine(Program.Swap(true));
    var a: [1 owned]R := [new R(3)];
    var s := a[0];
    for var i in 0..<3 do
      Console.WriteLine(s.N);
      a := [new R(i)];
      s := a[0];
    end;
    Console.WriteLine(s.N);
  end Main;
end Program;
