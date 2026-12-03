//! case: s28_3_11_9984
//! doc: spec
//! section: 28.3.11
//! title: a break inside a destructor's for-in over First() of a Select stops that loop only
//! rule: Such a temporary is disposed at the **end of the full expression** in which it is produced
//! cites: 28.3.11, 29.2, 28.9
//! expect: run
//! output: a
//!   a
//! notes: Harvested from the #10141 review (rev-m92b). The destructor's loop source is an unbound owned
//!   temporary of the full expression; the observable half is that every element prints.
module Conf;

import System.Collections.Linq;

public class Holder
  destructor
    using var ws: Array<string> := ["a", "bb", "ccc"];
    for var c in ws.Select(lambda(s) => s + "D").First() do
      if c.ToString() = "D" then break; end if;
      Console.Write(c.ToString());
    end for;
    Console.WriteLine("");
  end destructor;
end Holder;

public class Program
  public static method Once()
    using var h := new Holder();
  end Once;

  public static method Main()
    Once();
    Once();
  end Main;
end Program;
