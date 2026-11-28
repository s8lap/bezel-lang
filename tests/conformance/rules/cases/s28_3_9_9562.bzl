//! case: s28_3_9_9562
//! doc: spec
//! section: 28.3.9
//! title: a body-local alias stored under an `if` into an outer collection freezes its owner
//!   reassignment
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: reject
//! diagnostic: consume
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe
//!   r10_then_read_after_loop_via_return_in_loop). One path (j = 2) stores the borrow, and
//!   lst is read after the loop, so a path from each reassignment reaches a later use of the
//!   borrow.
module Conf;

public class Res
  public N: int := 7;
  public constructor() end constructor;
  public property Twice: int => this.N * 2;
end Res;

public class Program
  public static method Step(): int
    var a := new Res();
    var lst := new Array<Res>();
    for var j in 0 ..< 3 do
      var b := a;
      if j = 2 then
        lst.Add(b);
      end;
      a := new Res();
    end;
    return lst[0].N;
  end Step;
end Program;
