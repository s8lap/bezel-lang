//! case: s29_2_7984
//! doc: spec
//! section: 29.2
//! title: a bare `null` in a literal source makes the element type nullable
//! rule: The rule is that of the branches of an `if` expression (§20), a bare `null` and a `throw` included
//! cites: 29.2, 20
//! expect: run
//! output: a
//!   none
//! issue: 11636
module Conf;

public class Program
  public static method Main()
    for var x in ["a", null] do
      Console.WriteLine(x ?? "none");
    end;
  end Main;
end Program;
