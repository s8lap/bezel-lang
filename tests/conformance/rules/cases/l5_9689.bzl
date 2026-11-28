//! case: l5_9689
//! doc: stdlib
//! section: 5
//! title: a named IOrderedEnumerable over class elements chains ThenBy on a string member
//! rule: public method ThenBy<TKey>(key: (T) -> TKey): IOrderedEnumerable<T> where TKey: IComparable<TKey>;
//! cites: 5, 4.4
//! expect: run
//! output: 0
//!   mzax
//! issue: 9781
//! notes: Harvested from the #9781 review (r43-rev-c218-9781, probe p11_classes). OwningArray<Item> with (k,
//!   n) = (2,x) (1,z) (2,a) (1,m). OrderBy k then ThenBy n: k=1 {m,z}, k=2 {a,x}, the names concatenate
//!   to mzax.
module Conf;

public class Item
  public k: int;
  public n: string;

  public constructor(k: int, n: string)
    this.k := k;
    this.n := n;
  end constructor;
end Item;

public class Program
  public static method Main()
    var bad := 0;
    var last := "";
    for var i in 0..<100 do
      using var a := new OwningArray<Item>();
      a.Add(new Item(2, "x")); a.Add(new Item(1, "z")); a.Add(new Item(2, "a")); a.Add(new Item(1, "m"));
      var o: IOrderedEnumerable<Item> := a.OrderBy(lambda(it) => it.k);
      var sb := "";
      for var item in o.ThenBy(lambda(it) => it.n) do sb := sb + item.n; end for;
      last := sb;
      if sb <> "mzax" then bad += 1; end if;
    end for;
    Console.WriteLine(bad);
    Console.WriteLine(last);
  end Main;
end Program;
