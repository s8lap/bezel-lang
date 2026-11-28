//! case: s28_3_9_9559
//! doc: spec
//! section: 28.3.9
//! title: a body-local alias read after the owner is reassigned in the same pass freezes that
//!   reassignment
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: reject
//! diagnostic: consume
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe r05_read_after_reassign). The
//!   read of b follows the reassignment within the same pass: the boundary the #9678
//!   admission must not cross (the accepting twin is s28_3_9_9555).
module Conf;

public class Res
  public N: int := 7;
  public constructor() end constructor;
  public property Twice: int => this.N * 2;
end Res;

public class Program
  public static method Step(): int
    var acc := 0;
    var a := new Res();
    for var j in 0 ..< 3 do
      var b := a;
      a := new Res();
      acc := acc + b.N;
    end;
    return acc;
  end Step;
end Program;
