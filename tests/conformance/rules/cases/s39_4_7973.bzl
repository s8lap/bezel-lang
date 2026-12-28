//! case: s39_4_7973
//! doc: spec
//! section: 39.4
//! title: a fresh object that borrows from another temporary is not taken over
//! rule: A collection or an object is not taken over where it carries a borrow of another
//!   temporary
//! cites: 39.4, 40.2
//! expect: reject
//! diagnostic: temporary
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
  public static method Main()
    for var n in new Bag(new Item(3)).Where(lambda(i) => i > 0) do
      Console.WriteLine(n);
    end for;
  end Main;
end Program;
