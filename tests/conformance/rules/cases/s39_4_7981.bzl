//! case: s39_4_7981
//! doc: spec
//! section: 39.4
//! title: a query on a fresh object that borrows from a local may not be returned
//! rule: and carries the sources that it carries, read as §40.2 reads what a value carries
//! cites: 39.4, 40.2
//! expect: reject
//! diagnostic: borrow
//! issue: 11616
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Bag: IEnumerable<int>
  private _i: Item;

  public constructor(i: Item)
    _i := i;
  end constructor;

  public method GetEnumerator(): owned IEnumerator<int>
    yield return _i.N;
  end GetEnumerator;
end Bag;

public class Program
  static method Nums(): IEnumerable<int>
    using var a := new Item(3);
    return new Bag(a).Where(lambda(i) => i > 0);
  end Nums;

  public static method Main()
    using var q := Nums();
    Console.WriteLine(q.Count());
  end Main;
end Program;
