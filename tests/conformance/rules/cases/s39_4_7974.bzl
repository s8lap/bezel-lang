//! case: s39_4_7974
//! doc: spec
//! section: 39.4
//! title: a fresh object that borrows from a named one is taken over
//! rule: The result holds what it took over, disposes it once, after its own cleanup, and
//!   carries the sources that it carries.
//! cites: 39.4, 40.2
//! expect: run
//! output: 3
//!   after
//!   disposed 3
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
    using var a := new Item(3);
    for var n in new Bag(a).Where(lambda(i) => i > 0) do
      Console.WriteLine(n);
    end for;
    Console.WriteLine("after");
  end Main;
end Program;
