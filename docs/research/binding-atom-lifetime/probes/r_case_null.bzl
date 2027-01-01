module M;
import System;
import System.Collections.Generic;
import System.Collections.Linq;
import System.Threading;
import System.Threading.Tasks;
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
public record Pair(It: Item, K: int)
  public method Sum(): int => It.N + K;
end Pair;
public choice Slot Full(owned It: Item), Empty;
end Slot;
public class Out
  public static Flushed: int := 0;
  public method Put(): int => 0;
  destructor
    Flushed := 100;
  end destructor;
end Out;
public class Program
  static method MakeSlot(): Slot => Slot.Full(new Item(4));
  static method Make(n: int): owned Item => new Item(n);
  static method Find(n: int): owned Item? => (if n > 0 then new Item(n) else null);
  static method Say(s: string): int
    Console.WriteLine(s);
    return 1;
  end Say;
  static method Eat(owned i: Item): int => i.N;
  static method Fail(): int => throw new InvalidOperationException("boom");
  static method Each(xs: Array<int>): IEnumerable<int>
    try
      for var x in xs do yield return x; end;
    finally
      Console.WriteLine($"each cleanup sees {xs.Count}");
    end try;
  end Each;
  static method Arr(): owned Array<int> => [1,2,3];
  static method EatArr(owned xs: Array<int>): int
    var n := xs.Count;
    xs.Dispose();
    return n;
  end EatArr;
  static method EatI(owned i: Item): int
    var n := i.N;
    i.Dispose();
    return n;
  end EatI;
  static async method Later(): Task<int>
    await Task.Delay(1);
    Console.WriteLine("later");
    return 1;
  end Later;
  public static method Main()
    Console.WriteLine((case Find(0) of var r => (if r is null then 0 else r.N)));
  end Main;
end Program;
