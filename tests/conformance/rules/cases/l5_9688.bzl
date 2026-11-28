//! case: l5_9688
//! doc: stdlib
//! section: 5
//! title: a named IOrderedEnumerable local is released on every exit: early return, fall-through and throw
//! rule: public method ThenBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 31.2
//! expect: run
//! output: 0 17
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p07_early_return_throw). Early(a, k)
//!   returns the first element for even k, throws for odd k divisible by 3, and returns the last element
//!   otherwise. Over k in 0..<100 the throws are the odd multiples of 3: 17. The values come from
//!   OrderByDescending(x/10).ThenBy(x) over 12,25,21,18, which is 21 25 12 18: First 21, Last 18.
module Conf;

public class Program
  static method Early(a: Array<int>, k: int): int
    var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
    if k mod 2 = 0 then
      return o.ThenBy(lambda(x) => x).First();
    end if;
    if k mod 3 = 0 then
      throw new InvalidOperationException("boom");
    end if;
    return o.ThenBy(lambda(x) => x).Last();
  end Early;

  public static method Main()
    var bad := 0;
    var thrown := 0;
    for var i in 0..<100 do
      using var a := new Array<int>();
      a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      try
        var r := Early(a, i);
        if i mod 2 = 0 then
          if r <> 21 then bad += 1; end if;
        else
          if r <> 18 then bad += 1; end if;
        end if;
      catch
        e: InvalidOperationException => thrown += 1;
      end try;
    end for;
    Console.WriteLine($"{bad} {thrown}");
  end Main;
end Program;
