//! case: s15_4_9961
//! doc: spec
//! section: 15.4
//! title: an OwningDictionary literal of fresh values moved into an owned parameter, 100 times
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.4, 28.8
//! expect: run
//! output: 200
//! issue: 8498
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Take(owned x: OwningDictionary<string, Pt>): int
    using var hold := move x;
    return hold.Count;
  end Take;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 100 do
      var d: OwningDictionary<string, Pt> := ["a": new Pt(1), "b": new Pt(2)];
      acc := acc + Program.Take(move d);
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
