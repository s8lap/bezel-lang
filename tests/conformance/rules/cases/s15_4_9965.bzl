//! case: s15_4_9965
//! doc: spec
//! section: 15.4
//! title: an OwningDictionary literal returned through an owned return, 100 times
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.4, 28.8, 28.3
//! expect: run
//! output: 100
//! issue: 8498
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Make(): owned OwningDictionary<string, Pt>
    var d: OwningDictionary<string, Pt> := ["a": new Pt(1)];
    return d;
  end Make;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 100 do
      using var r := Program.Make();
      acc := acc + r.Count;
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
