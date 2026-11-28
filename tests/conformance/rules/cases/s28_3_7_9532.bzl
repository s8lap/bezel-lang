//! case: s28_3_7_9532
//! doc: spec
//! section: 28.3.7
//! title: move of an alias of the recipient of OwningDictionary.TryGetValue's out argument is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4, 22.6
//! expect: reject
//! diagnostic: borrow
//! issue: 9734
//! notes: Harvested from the #9734 review (r43-rev-c198-9734, probe u1_let_alias; admitted by the pre-fix base, which then freed the element twice). c is a copy of the borrow b, so it is a borrow of the same element.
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
    var f := d.TryGetValue("k", out b);
    var c := b;
    using var y := move c;
    sum += y!.v;
    Console.WriteLine(sum);
  end Main;
end Program;
