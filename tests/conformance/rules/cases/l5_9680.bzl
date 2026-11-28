//! case: l5_9680
//! doc: stdlib
//! section: 5
//! title: a named OrderBy then ThenBy then ThenByDescending chain orders by all three keys
//! rule: public method ThenByDescending<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 4.4
//! expect: run
//! output: 113 112 111 123 121 212 211 221
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p12_correctness). Each level is a named
//!   IOrderedEnumerable local. Source [121, 212, 111, 123, 211, 112, 221, 113]. Key 1 is x/100 ascending,
//!   key 2 is the tens digit ascending (ThenBy), key 3 is the units digit descending (ThenByDescending).
//!   Hand trace in the self-check file; result 113 112 111 123 121 212 211 221.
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
    var o3: IOrderedEnumerable<int> := o2.ThenByDescending(lambda(x) => x mod 10);
    Show(o3);
  end Main;
end Program;
