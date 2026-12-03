//! case: s15_4_7805
//! doc: spec
//! section: 15.4
//! title: a literal receiver under an int annotation on the local has no target type: rejected
//! rule: A collection literal has no standalone type.
//! cites: 15.4
//! expect: reject
//! diagnostic: target type
module Conf;

public class C
  public static method Main()
    var n: int := [1, 2].Count;
    Console.WriteLine(n.ToString());
  end Main;
end C;
