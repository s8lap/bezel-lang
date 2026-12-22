//! case: s15_4_0028
//! doc: spec
//! section: 15.4
//! title: a fresh trivial-dispose fill is a fresh-store error
//! rule: The rule covers the trivial-dispose shape and the full non-trivial set alike
//! cites: 15.4, 28.9
//! expect: reject
//! diagnostic: §15.4 fresh-store error
//! issue: 7426
module Conf;

public class Box
  public V: int := 1;
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var bs := new Array<Box>(2, new Box());
    Console.WriteLine(bs.Count);
  end Main;
end Program;
