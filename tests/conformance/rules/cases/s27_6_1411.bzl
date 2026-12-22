//! case: s27_6_1411
//! doc: spec
//! section: 27.6
//! title: a reference to int.TryParse does not convert to bool
//! rule: `var b: bool := int.TryParse;` is a compile error
//! cites: 27.6, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10688
module Conf;

public class Program
  public static method Main()
    var b: bool := int.TryParse;
    Console.WriteLine(b);
  end Main;
end Program;
