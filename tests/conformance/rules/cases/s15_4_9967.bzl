//! case: s15_4_9967
//! doc: spec
//! section: 15.4
//! title: two closure-local owning-literal stores, one with a fresh sibling element, are admitted
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.7
//! expect: run
//! stdout: 3
//! issue: 9715
//! notes: Harvested from the #9715 review (a01/a05 shape). Two closure-local owning stores in two lambdas,
//!   1 + 2 elements.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Take(xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Take;
  public static method Main()
    var f := lambda() => do
      var p := new Pt(1);
      return Program.Take([p]);
    end;
    var g := lambda() => do
      var q := new Pt(1);
      return Program.Take([q, new Pt(2)]);
    end;
    Console.WriteLine(f() + g());
  end Main;
end Program;
