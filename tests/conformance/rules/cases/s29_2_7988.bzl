//! case: s29_2_7988
//! doc: spec
//! section: 29.2
//! title: a dictionary literal may not be a loop source
//! rule: and so is a dictionary literal
//! cites: 29.2, 15.4
//! expect: reject
//! diagnostic: type
//! issue: 11636
module Conf;

public class Program
  public static method Main()
    for var e in ["a": 1] do
      Console.WriteLine(e.Value);
    end;
  end Main;
end Program;
