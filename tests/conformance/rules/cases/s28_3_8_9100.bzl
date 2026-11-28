//! case: s28_3_8_9100
//! doc: spec
//! section: 28.3.8
//! title: a move of a captured local that a called lambda wrote through a borrow out argument is rejected
//! rule: every value it is ever assigned: its set is the union, over its initializer and every
//!   assignment to it in any body
//! cites: 27.5, 28.3.7, 28.3.8
//! expect: reject
//! diagnostic: `move` is not admitted on a borrow
//! notes: Harvested from the #9795 review (r43-rev-c275-9795, probe producer
//!   reject_move_after_lambda_out_write_called (the issue repro)). b is a captured binding, so its
//!   source set is the union over every assignment to it in any body, and the lambda's `out b` write is
//!   such an assignment whose post-call value is a borrow of the dictionary's element (stdlib 4: `out
//!   is borrow`). At `move b` the read of b carries that borrow, so b is a borrow and there is nothing
//!   to transfer. A second error ground is excluded: the twin s28_3_7_9100 compiles with the `move`
//!   replaced by a read.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    var f := lambda() => d.TryGetValue("k", out b);
    var ok := f();
    using var y := move b;
    Console.WriteLine(ok.ToString());
    return 0;
  end Main;
end Program;
