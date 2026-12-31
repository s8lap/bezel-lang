//! case: s15_4_7981
//! doc: spec
//! section: 15.4
//! title: an owned value from an `await` may not be added to a borrowing collection
//! rule: One of these in a store position of a borrowing-family collection is a compile error at the store site
//! cites: 15.4, 30.5
//! expect: reject
//! diagnostic: fresh
//! issue: 11643
module Conf;

import System.Threading.Tasks;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Program
  static async method Load(): OwningTask<Item>
    await Task.Delay(1);
    return new Item(5);
  end Load;

  static async method Run(): Task<int>
    using var xs := new Array<Item>();
    xs.Add(await Load());
    return xs[0].N;
  end Run;

  public static method Main()
    Console.WriteLine(Run().Result);
  end Main;
end Program;
