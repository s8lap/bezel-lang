//! case: s28_3_7_9531
//! doc: spec
//! section: 28.3.7
//! title: move of the recipient of OwningDictionary.TryGetValue's out argument is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4, 22.6
//! expect: reject
//! diagnostic: borrow
//! issue: 9734
//! notes: Harvested from the #9734 review (r43-rev-c198-9734, probe w2_pos_then_inside; admitted by the pre-fix base, which then freed the element twice). TryGetValue "leaves the entry" in the dictionary (22.6; stdlib 4.9 marks the out as a borrow), so b borrows an element the
//!   dictionary still owns and `move b` has nothing to transfer. Accepting twin: s28_3_7_9537 (OwningStack.TryPop, which removes the element).
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var sum := 0;
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    if d.TryGetValue("k", out b) then
      using var y := move b;
      sum += y!.v;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
