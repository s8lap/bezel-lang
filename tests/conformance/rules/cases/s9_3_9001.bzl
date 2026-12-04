//! case: s9_3_9001
//! doc: spec
//! section: 9.3
//! title: a COMBINED-form record keeps both its generated primary and its body constructor
//! rule: A record may have both positional fields and a body:
//!   ... The auto-generated members are present and the body adds further members.
//!   ... A body constructor with a different parameter list is not required to
//!   chain to the primary
//! cites: 9.1, 9.3, 22.7
//! expect: run
//! stdout: 25
//! issue: 10232
//! notes: Harvested from the #10232 review (rev-n06's
//!   rev_n06_10232_twin_combined_form). The combined form: §9.1 generates the
//!   primary over the positional fields and the body declares a constructor of
//!   its own, so the construction surface holds both.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The record declares POSITIONAL fields, so §9.1 generates a primary
// constructor over them, and its body DECLARES a constructor with a different
// parameter list. `new Point2(5, 6)` binds the generated primary and
// `new Point2(7)` the declared one, so both spellings resolve.

public record Point2(X: int, Y: int)
  public constructor(scale: int)
    X := scale;
    Y := scale;
  end constructor;
end Point2;

public class Program
  public static method Main()
    var a := new Point2(5, 6);
    var b := new Point2(7);
    Console.WriteLine(a.X + a.Y + b.X + b.Y);
  end Main;
end Program;
