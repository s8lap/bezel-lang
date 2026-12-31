module M;
import System;
import System.Collections.Generic;
import System.Threading;
public class Item
  public N: int;
  public constructor(n: int)
    N := n;
  end constructor;
  destructor
    Console.WriteLine($"end {N}");
    N := -9;
  end destructor;
end Item;
public class Cell
  public owned F: Item := new Item(3);
end Cell;
public class Probe
  private _of: Item;
  public constructor(of: Item)
    _of := of;
  end constructor;
  public method Get(): int => _of.N;
  destructor
    Console.WriteLine($"probe sees {_of.N}");
  end destructor;
end Probe;
public class Program
  static method Make(n: int): owned Item => new Item(n);
  static method Say(s: string): int
    Console.WriteLine(s);
    return 1;
  end Say;
  static method Eat(owned i: Item): int => i.N;
  static method Fail(): int => throw new InvalidOperationException("boom");
  public static method Main()
    using var m := new Mutex();
    Console.WriteLine((var g := m.Acquire(); 1) + (var h := m.Acquire(); 2));
  end Main;
end Program;
