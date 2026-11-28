//! case: s28_3_7_9533
//! doc: spec
//! section: 28.3.7
//! title: move of the recipient of OwningDictionary.TryGetValue's out argument inside a case arm is rejected
//! rule: the marker on a borrow or fresh-producer right-hand side
//! cites: 28.3.7, 28.3.4, 22.6
//! expect: reject
//! diagnostic: borrow
//! issue: 9734
//! notes: Harvested from the #9734 review (r43-rev-c198-9734, probe u3_in_case; admitted by the pre-fix base, which then freed the element twice). The same borrow, spelled inside an arm's do-block.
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
    var n := 1;
    case n of
      1 => do
        var b: Pt? := null;
        var f := d.TryGetValue("k", out b);
        using var y := move b;
        sum += y!.v;
      end,
      _ => sum += 0
    end case;
    Console.WriteLine(sum);
  end Main;
end Program;
