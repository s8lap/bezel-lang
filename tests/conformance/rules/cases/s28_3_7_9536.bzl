//! case: s28_3_7_9536
//! doc: spec
//! section: 28.3.7
//! title: move of the recipient of TryGetValue's out var in an and-condition is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4, 22.6
//! expect: reject
//! diagnostic: borrow
//! issue: 9734
//! notes: Harvested from the #9734 review (r43-rev-c198-9734, probe v2_and_cond; admitted by the pre-fix base, which then freed the element twice). The out is introduced by `out var` inside a conjunction; the recipient is still the dictionary's borrow.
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
    if d.TryGetValue("k", out var b) and sum = 0 then
      using var y := move b;
      sum += y!.v;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
