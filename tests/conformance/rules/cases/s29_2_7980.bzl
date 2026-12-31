//! case: s29_2_7980
//! doc: spec
//! section: 29.2
//! title: a collection literal may be the source of a loop
//! rule: A sequence literal (§15.4) may be the source: `for var n in [2, 3, 5] do`
//! cites: 29.2, 15.4
//! expect: run
//! output: 2
//!   3
//!   5
//! issue: 11636
module Conf;

public class Program
  public static method Main()
    for var n in [2, 3, 5] do
      Console.WriteLine(n);
    end;
  end Main;
end Program;
