//! case: l5_9681
//! doc: stdlib
//! section: 5
//! title: ThenBy at the third level of a named chain, and the same chain inline, order by all three keys
//! rule: public method ThenBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 4.4
//! expect: run
//! output: 111 112 113 121 123 211 212 221
//!   113 112 111 123 121 212 211 221
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p12_correctness). Line 1 is the named
//!   chain with ThenBy (units ascending) at level three, reusing the named level-two local; line 2 is the
//!   inline OrderBy/ThenBy/ThenByDescending chain (units descending), the base-green control spelling.
//!   Source [121, 212, 111, 123, 211, 112, 221, 113].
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
    var a := new Array<int>();
    a.Add(121); a.Add(212); a.Add(111); a.Add(123); a.Add(211); a.Add(112); a.Add(221); a.Add(113);
    var o1: IOrderedEnumerable<int> := a.OrderBy(lambda(x) => x / 100);
    var o2: IOrderedEnumerable<int> := o1.ThenBy(lambda(x) => (x / 10) mod 10);
    var o3: IOrderedEnumerable<int> := o2.ThenBy(lambda(x) => x mod 10);
    Show(o3);
    Show(a.OrderBy(lambda(x) => x / 100).ThenBy(lambda(x) => (x / 10) mod 10).ThenByDescending(lambda(x) => x mod 10));
  end Main;
end Program;
