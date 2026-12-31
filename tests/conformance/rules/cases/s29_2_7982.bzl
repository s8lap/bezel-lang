//! case: s29_2_7982
//! doc: spec
//! section: 29.2
//! title: a fresh object with a destructor is rejected in a literal that is a loop source
//! rule: The literal is therefore a borrowing one, and its elements are judged as in that declaration
//! cites: 29.2, 15.4
//! expect: reject
//! diagnostic: fresh
//! issue: 11636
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

public class Program
  public static method Main()
    for var x in [new Item(1), new Item(2)] do
      Console.WriteLine(x.N);
    end;
  end Main;
end Program;
