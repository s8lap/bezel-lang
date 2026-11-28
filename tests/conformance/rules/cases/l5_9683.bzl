//! case: l5_9683
//! doc: stdlib
//! section: 5
//! title: ThenBy and ThenByDescending after OrderByDescending order within each descending group
//! rule: public method ThenBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 4.4
//! expect: run
//! output: 31 32 21 22 11 12
//!   32 31 22 21 12 11
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p12_correctness). Source [31, 12, 22, 11,
//!   32, 21]. OrderByDescending(x/10) puts groups 3, 2, 1 in that order; the secondary key x mod 10 then
//!   orders inside each group, ascending for ThenBy and descending for ThenByDescending.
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
    var d: IOrderedEnumerable<int> := b.OrderByDescending(lambda(x) => x / 10);
    Show(d.ThenBy(lambda(x) => x mod 10));
    Show(d.ThenByDescending(lambda(x) => x mod 10));
  end Main;
end Program;
