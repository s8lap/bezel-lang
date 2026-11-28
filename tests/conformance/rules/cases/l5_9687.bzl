//! case: l5_9687
//! doc: stdlib
//! section: 5
//! title: aliases and moved copies of a named IOrderedEnumerable each chain ThenBy and ThenByDescending
//! rule: public method ThenByDescending<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 28.8.1
//! expect: run
//! output: 0
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p08_alias_adopt). Two plain aliases of one
//!   named local, and two `move` adoptions (`using var ad := move m` and a typed `var ad2 := move m2`),
//!   each chained and read with First(). Source 12,25,21,18: OrderByDescending(x/10).ThenBy(x).First() is
//!   21; OrderBy(x/10).ThenByDescending(x).First() is 18 (groups 12,18 then 25,21; descending in the
//!   first group puts 18 first).
module Conf;

public class Program
  public static method Main()
    var bad := 0;
    for var i in 0..<100 do
      using var a := new Array<int>();
      a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
      var al: IOrderedEnumerable<int> := o;
      var al2 := o;
      if al.ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
      if al2.ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
      var m: IOrderedEnumerable<int> := a.OrderBy(lambda(x) => x / 10);
      using var ad := move m;
      if ad.ThenByDescending(lambda(x) => x).First() <> 18 then bad += 1; end if;
      var m2: IOrderedEnumerable<int> := a.OrderBy(lambda(x) => x / 10);
      var ad2: IOrderedEnumerable<int> := move m2;
      if ad2.ThenByDescending(lambda(x) => x).First() <> 18 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
  end Main;
end Program;
