//! case: s39_1_7986
//! doc: spec
//! section: 39.1
//! title: a local that an `out` argument filled may not be used after its only source was disposed
//! rule: Where a function value is invoked, the receiver is the function value, which contributes its source set
//! cites: 39.1, 39.3
//! expect: reject
//! diagnostic: disposed
//! issue: 11649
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
    var x := new Item(1);
    var get := lambda(out r: Item) => do r := x; end;
    get(out var v);
    x.Dispose();
    Console.WriteLine(v.N);
  end Main;
end Program;
