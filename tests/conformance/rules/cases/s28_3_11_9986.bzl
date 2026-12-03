//! case: s28_3_11_9986
//! doc: spec
//! section: 28.3.11
//! title: a return in a destructor's for-in over First() of a Select leaves after the first element
//! rule: Such a temporary is disposed at the **end of the full expression** in which it is produced
//! cites: 28.3.11, 21.7, 29.2
//! expect: run
//! output: aa
//! notes: Harvested from the #10141 review (rev-m92b). The destructor's loop source is an unbound owned
//!   temporary of the full expression; the observable half is that every element prints.
//!   A return; in a destructor exits the destructor (section 21.7), so no newline is written there; Main writes it.
module Conf;

import System.Collections.Linq;

public class Holder
  destructor
    using var ws: Array<string> := ["a", "bb", "ccc"];
    for var c in ws.Select(lambda(s) => s + "D").First() do
      Console.Write(c.ToString());
      return;
    end for;
  end destructor;
end Holder;

public class Program
  public static method Once()
    using var h := new Holder();
  end Once;

  public static method Main()
    Once();
    Once();
    Console.WriteLine("");
  end Main;
end Program;
