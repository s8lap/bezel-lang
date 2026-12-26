//! case: s39_2_6409
//! doc: spec
//! section: 39.2
//! title: a record that the loop body binds and reads does not keep the source that the body then
//!   replaces
//! rule: A borrow is live at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 39.2, 39.1
//! expect: run
//! output: 6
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
    var sum := 0;
    for var i in 2..4 do
      var item := current;
      var view := new View(item);
      case view of View(var seen) => do sum := sum + seen.N; end end case;
      current := new R(i);
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
