//! case: s29_2_7985
//! doc: spec
//! section: 29.2
//! title: an empty literal has no element type and may not be a loop source
//! rule: An empty literal, a literal with no such type, and an element that has no type of its own
//! cites: 29.2, 15.4
//! expect: reject
//! diagnostic: type
//! issue: 11636
module Conf;

public class Program
  public static method Main()
    for var x in [] do
      Console.WriteLine(1);
    end;
  end Main;
end Program;
