//! case: s39_4_7989
//! doc: spec
//! section: 39.4
//! title: a chain over a named object does not freeze what the object borrows
//! rule: What a collection or an object carries is read as §40.2 reads it.
//! cites: 39.4, 40.2
//! expect: run
//! output: 1
//!   3
//!   disposed 3
//!   after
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
  static method Eat(owned i: Item)
    Console.WriteLine(i.N);
  end Eat;

  public static method Main()
    var a := new Item(3);
    using var bag := new Bag(a);
    using var q := bag.Where(lambda(i) => i > 0).Select(lambda(i) => i * 2);
    Console.WriteLine(q.Count());
    Eat(move a);
    Console.WriteLine("after");
  end Main;
end Program;
