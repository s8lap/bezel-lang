//! case: l5_9686
//! doc: stdlib
//! section: 5
//! title: a named IOrderedEnumerable moved into an owned field still chains ThenBy through the field
//! rule: public method ThenBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 28.8.1
//! expect: run
//! output: 0
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p02_move_into_field). The named local is
//!   handed to an `owned` constructor parameter with `move` (spec 28.8.1) and stored in an `owned` field
//!   of interface type (spec 28.5 admits an interface type). h.o.ThenBy(x).First() over source
//!   12,25,21,18 with OrderByDescending(x/10) is 21.
module Conf;

public class Holder
  public owned o: IOrderedEnumerable<int>;

  public constructor(owned o: IOrderedEnumerable<int>)
    this.o := o;
  end constructor;
end Holder;

public class Program
  public static method Main()
    var bad := 0;
    for var i in 0..<100 do
      using var a := new Array<int>();
      a.Add(12); a.Add(25); a.Add(21); a.Add(18);
      var o: IOrderedEnumerable<int> := a.OrderByDescending(lambda(x) => x / 10);
      using var h := new Holder(move o);
      if h.o.ThenBy(lambda(x) => x).First() <> 21 then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
  end Main;
end Program;
