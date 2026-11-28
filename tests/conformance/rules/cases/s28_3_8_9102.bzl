//! case: s28_3_8_9102
//! doc: spec
//! section: 28.3.8
//! title: move b! into an owned parameter after a lambda borrow-out write of captured b is rejected
//! rule: every value it is ever assigned: its set is the union, over its initializer and every
//!   assignment to it in any body
//! cites: 27.5, 28.3.7, 28.3.8, 17.8
//! expect: reject
//! diagnostic: a borrow cannot be passed where an `owned` value is required
//! notes: Harvested from the #9795 review (r43-rev-c275-9795, probe v11). Take takes an `owned`
//!   parameter and is given `move b!`. b is a captured binding whose set includes the borrow written
//!   through `out b`, so `move b!` moves a borrow and cannot satisfy the owned parameter. The `move x!`
//!   spelling is a legal marked transfer for an owned b (17.8).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Take(owned p: Pt): int => p.v;

  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    var f := lambda() => d.TryGetValue("k", out b);
    var ok := f();
    var r := Take(move b!);
    Console.WriteLine(r.ToString());
    return 0;
  end Main;
end Program;
