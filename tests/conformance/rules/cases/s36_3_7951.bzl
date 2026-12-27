//! case: s36_3_7951
//! doc: spec
//! section: 36.3
//! title: a borrow may be assigned to a loop variable over a borrowing source
//! rule: are borrowed-state bindings, so `x := new Item(9);` in the body of `for var x in xs
//!   do` is rejected
//! cites: 36.3, 29.2
//! expect: run
//! output: 7
//!   disposed 7
//!   disposed 1
//! issue: 11618
module Conf;

public class Item
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Eat(owned o: Item): int => N + o.N;

  destructor
    Console.WriteLine($"disposed {N}");
  end destructor;
end Item;

public class Program
  public static method Main()
    using var xs: OwningArray<Item> := [new Item(1)];
    using var o := new Item(7);
    for var x in xs do
      x := o;
      Console.WriteLine(x.N);
    end for;
  end Main;
end Program;
