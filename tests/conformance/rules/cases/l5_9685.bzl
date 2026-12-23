//! case: l5_9685
//! doc: stdlib
//! section: 5
//! title: a named OrderByDescending local returned from a method still chains ThenBy
//! rule: public method ThenBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 28.3
//! expect: run
//! output: 0
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p01_return_named). Mk returns its named
//!   IOrderedEnumerable local; the caller chains ThenBy(x).First(). Source 12,25,21,18;
//!   OrderByDescending(x/10) groups 25,21 then 12,18; ThenBy(x) puts 21 first. bad counts iterations
//!   whose first element was not 21. Wrong on the base; the base also leaks per iteration (not observable
//!   here).
module Conf;

public class Program
  static method Mk(a: Array<int>): owned IOrderedEnumerable<int>
    var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
    return o;
  end Mk;

  public static method Main()
    var bad := 0;
    for var i in 0..<100 do
      using var a := new Array<int>();
      a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      if Mk(a).ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
  end Main;
end Program;
