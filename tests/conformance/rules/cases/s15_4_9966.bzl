//! case: s15_4_9966
//! doc: spec
//! section: 15.4
//! title: a closure-local owned element in an owning literal is a consume the closure owns
//! rule: For owning targets, the literal's element expressions must produce owned values; ownership
//!   transfers from each expression into the constructed collection.
//! cites: 15.4, 28.3.7, 28.3.1
//! expect: run
//! stdout: 1
//! issue: 9715
//! notes: Harvested from the #9715 review (a01). Accepting twin of s28_3_7_9950: p is declared inside the
//!   closure, so it is not a captured binding and the store consumes it.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Take(owned xs: OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Take;
  public static method Main()
    var f := lambda() => do
      var p := new Pt(1);
      return Program.Take([p]);
    end;
    Console.WriteLine(f());
  end Main;
end Program;
