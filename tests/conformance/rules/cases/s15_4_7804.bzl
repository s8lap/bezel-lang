//! case: s15_4_7804
//! doc: spec
//! section: 15.4
//! title: a parenthesised literal as a member-access receiver has no target type: rejected (#10154)
//! rule: A collection literal has no standalone type.
//! cites: 15.4
//! expect: reject
//! diagnostic: target type
module Conf;

public class C
  public static method Main()
    Console.WriteLine(([1, 2]).Count.ToString());
  end Main;
end C;
