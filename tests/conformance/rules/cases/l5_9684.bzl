//! case: l5_9684
//! doc: stdlib
//! section: 5
//! title: an IOrderedEnumerable parameter accepts a named, an inline and a re-chained ordered query
//! rule: public method ThenByDescending<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 4.4
//! expect: run
//! output: 0
//!   18 15 14 12 25 21 | 18 14 12 15 25 21 | 18 14 12 15 25 21
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p15_param_named_and_chain), rewritten
//!   without the trailing space. F(o) calls ThenByDescending on its IOrderedEnumerable parameter. Called
//!   three ways, 100 times each: with a named OrderBy local, with an inline OrderBy().ThenBy() chain, and
//!   with a named local re-chained by ThenBy. Source [12, 25, 21, 18, 15, 14]. Line 1 is the count of
//!   iterations whose string differed from the expectation.
module Conf;

public class Program
  static method F(o: IOrderedEnumerable<int>): string
    var sb := "";
    for var v in o.ThenByDescending(lambda(x) => x) do
      if sb.Length > 0 then sb := sb + " "; end if;
      sb := sb + $"{v}";
    end for;
    return sb;
  end F;

  public static method Main()
    var bad := 0;
    var last := "";
    for var i in 0..<100 do
      using var a := new Array<int>();
      a.Add(12); a.Add(25); a.Add(21); a.Add(18); a.Add(15); a.Add(14);
      var o: IOrderedEnumerable<int> := a.OrderBy(lambda(x) => x / 10);
      last := F(o) + " | " + F(a.OrderBy(lambda(x) => x / 10).ThenBy(lambda(x) => x mod 2)) + " | " + F(o.ThenBy(lambda(x) => x mod 2));
      if last <> "18 15 14 12 25 21 | 18 14 12 15 25 21 | 18 14 12 15 25 21" then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    Console.WriteLine(last);
  end Main;
end Program;
