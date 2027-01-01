//! case: s39_3_7996
//! doc: spec
//! section: 39.3
//! title: a captured local may not be read after every one of its sources was disposed
//! rule: every value in the holder's source set (K2.2) has been so disposed on every path to the use
//! cites: 39.3, 39.1
//! expect: reject
//! diagnostic: disposed
//! issue: 11648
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

public record View(It: Item, K: int);

public class Program
  public static method Main()
    var y := new Item(4);
    var x := new Item(1);
    var v := new View(y, 0);
    var set := lambda() => do v := new View(x, 1); end;
    set();
    x.Dispose();
    y.Dispose();
    Console.WriteLine(v.It.N);
  end Main;
end Program;
