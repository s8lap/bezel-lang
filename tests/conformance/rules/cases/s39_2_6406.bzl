//! case: s39_2_6406
//! doc: spec
//! section: 39.2
//! title: a use that a returning branch does not reach leaves the borrow dead in that branch
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2
//! expect: run
//! output: 2
//!   1
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  static method Show(replace: bool)
    var value := new R(1);
    var alias := value;
    if replace then
      value := new R(2);
      Console.WriteLine(value.N);
      return;
    end;
    Console.WriteLine(alias.N);
  end Show;
  public static method Main()
    Program.Show(true);
    Program.Show(false);
  end Main;
end Program;
