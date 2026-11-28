//! case: s28_3_9_9556
//! doc: spec
//! section: 28.3.9
//! title: a body-local alias stored into an outer collection freezes the reassignment of its
//!   owner
//! rule: A borrow is *live* at a consume site when some path from the site reaches a later use of
//!   it
//! cites: 28.3, 28.11
//! expect: reject
//! diagnostic: consume
//! issue: 9678
//! notes: Harvested from the #9678 review (r43-rev-c200-9678, probe r01_list_add). The stored
//!   borrow of a is read after the loop through lst[0], so the reassignment is a consume of
//!   a live borrow.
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
      lst.Add(b);
      a := new Res();
    end;
    return lst[0].N;
  end Step;
end Program;
