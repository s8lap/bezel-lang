//! case: s28_3_7_9611
//! doc: spec
//! section: 28.3.7
//! title: a borrow bound from an element read through const is only read, and the owner is unchanged
//! rule: Reading an owned local in a borrowing position leaves `x` unchanged
//! cites: 28.3.7, 28.3.4
//! expect: run
//! stdout: 2
//! issue: 9722
//! notes: Accepting twin of the 9601-9608 rejects: the same const element borrow with no `move`. Reading the borrow and the
//!   owner each yields the element, 1 + 1.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    using var xs: OwningArray<Pt> := [new Pt(1), new Pt(2)];
    const b := xs[0];
    Console.WriteLine(b.v + xs[0].v);
    return 0;
  end Main;
end Program;
