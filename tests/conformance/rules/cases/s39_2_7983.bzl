//! case: s39_2_7983
//! doc: spec
//! section: 39.2
//! title: an inline array freezes the object that its literal borrows
//! rule: The inline array in `var ys: [1]Item := [x];` is a holder
//! cites: 39.2, 15.1.2
//! expect: reject
//! diagnostic: borrow
//! issue: 11642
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
  static method Eat(owned x: Item): int => x.N;

  public static method Main()
    var x := new Item(1);
    var ys: [1]Item := [x];
    Console.WriteLine(Eat(move x));
    Console.WriteLine(ys[0].N);
  end Main;
end Program;
