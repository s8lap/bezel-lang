//! case: s28_3_7_9534
//! doc: spec
//! section: 28.3.7
//! title: move of the recipient of SortedDictionary.TryGetValue's out argument is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4, 22.6
//! expect: reject
//! diagnostic: borrow
//! issue: 9734
//! notes: Harvested from the #9734 review (r43-rev-c198-9734, probe u8_sorted; admitted by the pre-fix base, which then freed the element twice). SortedDictionary is a borrowing dictionary: its element is the local p, so b borrows p and `move b` would adopt a second owner.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var sum := 0;
    var d := new SortedDictionary<string, Pt>();
    using var p := new Pt(3);
    d.Add("k", p);
    var b: Pt? := null;
    var f := d.TryGetValue("k", out b);
    using var y := move b;
    sum += y!.v;
    Console.WriteLine(sum);
  end Main;
end Program;
