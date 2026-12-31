//! case: s15_4_7980
//! doc: spec
//! section: 15.4
//! title: an owned value from an `await` is a fresh element that a borrowing literal rejects
//! rule: an `await` that gives an owned value (§30.5), as in `[await Load()]`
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
    var xs: Array<Item> := [await Load()];
    return xs[0].N;
  end Run;

  public static method Main()
    Console.WriteLine(Run().Result);
  end Main;
end Program;
