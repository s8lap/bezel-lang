//! case: l5_9682
//! doc: stdlib
//! section: 5
//! title: ThenBy and ThenByDescending over a constant key keep the stable OrderBy order
//! rule: equal keys retain source order
//! cites: 5, 4.4
//! expect: run
//! output: 12 11 22 21 31 32
//!   12 11 22 21 31 32
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p12_correctness). Source [31, 12, 22, 11,
//!   32, 21]; the primary key x/10 ties are 12,11 / 22,21 / 31,32 in source order. A constant secondary
//!   key ties everywhere, so stability (stdlib 4.4 Sorting contract (1)) keeps that order for both ThenBy
//!   and ThenByDescending.
module Conf;

public class Program
  static method Show(s: IEnumerable<int>)
    var sb := "";
    for var v in s do
      if sb.Length > 0 then sb := sb + " "; end if;
      sb := sb + $"{v}";
    end for;
    Console.WriteLine(sb);
  end Show;

  public static method Main()
    var b := new Array<int>();
    b.Add(31); b.Add(12); b.Add(22); b.Add(11); b.Add(32); b.Add(21);
    var s: IOrderedEnumerable<int> := b.OrderBy(lambda(x) => x / 10);
    Show(s.ThenBy(lambda(x) => 0));
    Show(s.ThenByDescending(lambda(x) => 0));
  end Main;
end Program;
