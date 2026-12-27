module T;
public class Item
  public N: int;
  public constructor(n: int)
    N := n;
  end constructor;
  destructor
    Console.WriteLine($"d{N}");
  end destructor;
end Item;
public class Cell
  public owned Items: OwningArray<Item> := [new Item(1), new Item(2)];
  destructor
    Console.WriteLine("cell");
  end destructor;
end Cell;
public class Cfg
  public N: int := 2;
  destructor
    Console.WriteLine("cfg");
  end destructor;
end Cfg;
public class Src
  public N: int := 5;
  public method Gen(): IOwningEnumerable<Item>
    yield return new Item(N);
    yield return new Item(N + 1);
  end Gen;
  public method Each(): IEnumerable<int>
    yield return N;
    yield return N + 1;
  end Each;
  destructor
    Console.WriteLine("src");
  end destructor;
end Src;
public class Program
  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];
  static method Load(c: Cfg): owned OwningArray<Item> => [new Item(c.N)];
  static method Show(c: Cell): int
    Console.WriteLine("body");
    return 1;
  end Show;
  public static method Main()
    do
      using var all := Make();
      using var q := all.Where(lambda(i) => i.N > 0);
      var f := q.First();
      Console.WriteLine(f.N);
    end;
    Console.WriteLine("after");
  end Main;
end Program;
