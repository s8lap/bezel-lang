//! case: s28_3_7_9959
//! doc: spec
//! section: 28.3.7
//! title: a captured owned local read as an element of a borrowing Array literal is admitted
//! rule: Inside a closure, a captured owned binding — an owned local or `owned` parameter of the
//!   enclosing body — is uniformly in **borrow state**: reads borrow
//! cites: 28.3.7, 15.4
//! expect: run
//! stdout: 1
//! issue: 9715
//! notes: Harvested from the #9715 review (a04_borrow_array). The target Array<Pt> is borrowing-family
//!   (15.4), so the read of the captured p is a borrow, not a consume.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Peek(xs: Array<Pt>): int
    return xs.Count;
  end Peek;
  public static method Main()
    var p := new Pt(3);
    var f := lambda() => Program.Peek([p]);
    Console.WriteLine(f());
  end Main;
end Program;
