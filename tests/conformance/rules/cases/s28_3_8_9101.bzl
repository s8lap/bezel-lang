//! case: s28_3_8_9101
//! doc: spec
//! section: 28.3.8
//! title: a move of a captured local that a never-called lambda borrow-out writes is rejected
//! rule: whatever the assignment's position relative to the capture or to the read
//! cites: 27.5, 28.3.7, 28.3.8
//! expect: reject
//! diagnostic: `move` is not admitted on a borrow
//! notes: Harvested from the #9795 review (r43-rev-c275-9795, probe ROW 2 (never-called lambda)). The
//!   analysis follows no invocation, so the lambda's `out b` write counts at the `move b` read whether
//!   or not f is ever called; clause 1's union is over every assignment to the captured binding in any
//!   body, whatever its position. Same verdict as s28_3_8_9100 without the call. The twin s28_3_7_9102
//!   shows the program shape accepted when the lambda writes a different local.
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
    using var y := move b;
    Console.WriteLine("moved");
    return 0;
  end Main;
end Program;
