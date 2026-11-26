//! case: s20_9970
//! doc: spec
//! section: 20
//! title: an if-expression with one fresh arm and one named-local arm in an owning literal element is
//!   rejected
//! rule: owned arms meet to owned, borrowed arms to borrowed with unioned source constraints, mixed arms
//!   are rejected
//! cites: 20, 28.3, 15.4
//! expect: reject
//! diagnostic: mixed
//! issue: 8498
//! notes: One arm is a fresh producer (owned), the other an unmarked read of a named owned local (a borrow
//!   arm): mixed arms.
module Conf;

public class Pt
  public v: int;

  public constructor(v: int)
    this.v := v;
  end constructor;
end Pt;

public class Program
  public static method Take(owned x: OwningArray<Pt>): int
    using var hold := move x;
    return hold.Count;
  end Take;

  public static method Main()
    var i := 0;
    var p := new Pt(1);
    var arr: OwningArray<Pt> := [(if i mod 2 = 0 then new Pt(1) else p)];
    Console.WriteLine(Program.Take(move arr));
  end Main;
end Program;
