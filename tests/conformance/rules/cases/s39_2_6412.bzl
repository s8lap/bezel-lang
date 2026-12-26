//! case: s39_2_6412
//! doc: spec
//! section: 39.2
//! title: an arm that may break out of its loop does not end the borrow that is read after the
//!   loop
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
  static method Find(): int
    var a := new R(1);
    var b := a;
    for var i in 1..3 do
      if i = 1 then
        a := new R(10);
        if a.N = 10 then break; end;
        return 0;
      end;
    end;
    return b.N;
  end Find;

  public static method Main()
    Console.WriteLine(Program.Find());
  end Main;
end Program;
