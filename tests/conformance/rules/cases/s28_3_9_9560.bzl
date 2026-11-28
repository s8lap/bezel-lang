//! case: s28_3_9_9560
//! doc: spec
//! section: 28.3.9
//! title: an outer-body alias read in an inner loop freezes the owner reassignment in that inner
//!   loop
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: reject
//! diagnostic: consume
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe
//!   r06_outer_holder_inner_consume). The next inner pass reads the same b after the
//!   reassignment, so a path from the consume reaches a later use. The accepting twin is
//!   s28_3_9_9554.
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
      for var m in 0 ..< 2 do
        acc := acc + b.N;
        a := new Res();
      end;
    end;
    return acc;
  end Step;
end Program;
