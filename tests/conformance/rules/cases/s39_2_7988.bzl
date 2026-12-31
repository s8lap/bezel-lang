//! case: s39_2_7988
//! doc: spec
//! section: 39.2
//! title: a record formed over `T` holds a live borrow at a class
//! rule: and for a value type formed over one (`Box<T>` over `record Box<T>(V: T)`)
//! cites: 39.2, 3.6, 9.7
//! expect: reject
//! diagnostic: live
//! issue: 11645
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

public record Box<T>(V: T);

public class Cup<T>
  public B: Box<T>;

  public constructor(b: Box<T>)
    B := b;
  end constructor;
end Cup;

public class Program
  static method Eat<T>(owned c: Cup<T>): int => 1;

  static method Go<T>(owned c: Cup<T>)
    var b := c.B;
    var n := Eat<T>(move c);
    Console.WriteLine(Show<T>(b) + n);
  end Go;

  static method Show<T>(b: Box<T>): int => 1;

  public static method Main()
    using var a := new Item(3);
    Go<Item>(new Cup<Item>(new Box<Item>(a)));
  end Main;
end Program;
