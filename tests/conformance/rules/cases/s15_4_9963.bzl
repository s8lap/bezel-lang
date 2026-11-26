//! case: s15_4_9963
//! doc: spec
//! section: 15.4
//! title: an OwningArray<IRank> literal of a fresh class element moved into an owned parameter
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.4, 28.8
//! expect: run
//! output: 100
//! issue: 8498
module Conf;

public interface IRank
  method Rank(): int;
end IRank;

public class Pt: IRank
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;

  public method Rank(): int => v;
end Pt;

public class Program
  public static method TI(owned x: OwningArray<IRank>): int
    using var hold := move x;
    return hold.Count;
  end TI;

  public static method Main()
    var acc := 0;
    for var i in 0 ..< 100 do
      var arr: OwningArray<IRank> := [new Pt(1)];
      acc := acc + Program.TI(move arr);
    end for;
    Console.WriteLine(acc);
  end Main;
end Program;
