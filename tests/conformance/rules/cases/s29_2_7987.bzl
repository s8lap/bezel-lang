//! case: s29_2_7987
//! doc: spec
//! section: 29.2
//! title: a nested literal has no type of its own in a literal source
//! rule: an element that has no type of its own, such as a nested literal, are compile errors
//! cites: 29.2, 15.4
//! expect: reject
//! diagnostic: type
//! issue: 11636
module Conf;

public class Program
  public static method Main()
    for var x in [[1, 2], [3]] do
      Console.WriteLine(x.Count);
    end;
  end Main;
end Program;
