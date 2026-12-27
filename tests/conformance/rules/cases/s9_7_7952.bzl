//! case: s9_7_7952
//! doc: spec
//! section: 9.7
//! title: a nested record that is built from a fresh object is rejected at the inner construction
//! rule: while `new Box(new G(new Item(1)), log)` is rejected at the inner construction
//! cites: 9.7
//! expect: reject
//! diagnostic: temporary
//! issue: 11615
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

public record G(V: Item);
public record Box(V: G, Log: Item);

public class Program
  public static method Main()
    using var log := new Item(2);
    var box := new Box(new G(new Item(1)), log);
    Console.WriteLine(box.Log.N);
  end Main;
end Program;
