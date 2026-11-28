//! case: s28_3_9_9558
//! doc: spec
//! section: 28.3.9
//! title: a closure over a body-local alias stored into an outer collection freezes its owner
//!   reassignment
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: reject
//! diagnostic: consume
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe r04_closure_stored). The
//!   stored closure captures b, a borrow of a, and is called after the loop (K5.5: a borrow
//!   is live through a closure value that is itself still live).
module Conf;

public class Res
  public N: int := 7;
  public constructor() end constructor;
  public property Twice: int => this.N * 2;
end Res;

public class Program
  public static method Step(): int
    var a := new Res();
    var fs := new Array<() -> int>();
    for var j in 0 ..< 3 do
      var b := a;
      fs.Add(lambda(): int => b.N);
      a := new Res();
    end;
    return fs[0]();
  end Step;
end Program;
