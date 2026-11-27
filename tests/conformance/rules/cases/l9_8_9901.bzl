//! case: l9_8_9901
//! doc: stdlib
//! section: 9.8
//! title: a Range property declared as a property cannot be called with method-call syntax
//! rule: public readonly property Step: long;             // default 1; signed to support descending
//! cites: 9.8, 26.5
//! expect: reject
//! diagnostic: step
//! notes: Harvested from the #9497 review (r43-rev-m242-9497, call_step). Stdlib 9.8 declares `Step` as a
//!   property, so `r.Step()` names an instance member and calls it as a method: spec 26.5 rule 1 commits
//!   instance resolution on the member name and a failing lookup is a compile error citing that member,
//!   with no fall back. The accepting twin is the read spelling `r.Step` in l9_8_9900.
module Conf;

public class Program
  public static method Main(): int
    var r := 1..10 step 2;
    Console.WriteLine($"{r.Step()}");
    return 0;
  end Main;
end Program;
