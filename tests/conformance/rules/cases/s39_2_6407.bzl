//! case: s39_2_6407
//! doc: spec
//! section: 39.2
//! title: the value of an assignment reads a borrow of the variable before the store ends it
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 38.3
//! expect: run
//! output: 2
module Conf;

public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -99; end destructor;
end R;

public class Program
  public static method Main()
    var value := new R(1);
    var alias := value;
    value := new R(alias.N + 1);
    Console.WriteLine(value.N);
  end Main;
end Program;
