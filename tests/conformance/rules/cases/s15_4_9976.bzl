//! case: s15_4_9976
//! doc: spec
//! section: 15.4
//! title: an OwningArray<IRank> literal element that is a fresh new is accepted (twin of the parameter)
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.8, 28.3.4
//! expect: run
//! output: 1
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

  public static method F(p: Pt): int
    var a: OwningArray<IRank> := [new Pt(p.v)];
    return Program.TI(move a);
  end F;

  public static method Main()
    using var p := new Pt(1);
    Console.WriteLine(Program.F(p));
  end Main;
end Program;
