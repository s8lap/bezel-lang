//! case: s15_4_9973
//! doc: spec
//! section: 15.4
//! title: an OwningDictionary literal value read from an owned field's value is a borrow and is rejected
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.8, 28.3.4
//! expect: reject
//! diagnostic: owned
//! issue: 8498
module Conf;

public class Box
  public owned f: Pt?;

  public constructor()
    this.f := null;
  end constructor;
end Box;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;

  public method Peek(): Pt? => this;
end Pt;

public class Program
  public static method Take(owned x: OwningDictionary<string, Pt>): int
    using var hold := move x;
    return hold.Count;
  end Take;

  public static method Main()
    using var b := new Box();
    b.f := new Pt(3);
    var d: OwningDictionary<string, Pt> := ["a": b.f!];
    Console.WriteLine(Program.Take(move d));
  end Main;
end Program;
