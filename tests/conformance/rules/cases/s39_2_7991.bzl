//! case: s39_2_7991
//! doc: spec
//! section: 39.2
//! title: an assignment to a captured local does not end the borrow that it held, at a direct read
//! rule: even where an assignment stands between the consume and the read
//! cites: 39.2, 39.1
//! expect: reject
//! diagnostic: live
//! issue: 11647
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
  static method Eat(owned x: Item): int
    return x.N;
  end Eat;

  static method Go(y: Item): int
    var x := new Item(1);
    var v := new View(y, 0);
    var show := lambda(): int => v.It.N;
    v := new View(x, 1);
    var n := show() + Eat(move x);
    v := new View(y, 2);
    return n + v.It.N;
  end Go;

  public static method Main()
    using var y := new Item(4);
    Console.WriteLine(Go(y));
  end Main;
end Program;
