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
public class Program
  static method Make(): owned OwningArray<Item> => [new Item(1), new Item(2)];
  static method Load(c: Cfg): owned OwningArray<Item> => [new Item(c.N)];
  static method Show(c: Cell): int
    Console.WriteLine("body");
    return 1;
  end Show;
  public static method Main()

    for var x in Make().Where(lambda(i) => i.N > 0) do
      Console.WriteLine(x.N);
    end;
    Console.WriteLine("after");
  end Main;
end Program;
