//! case: s27_3_7983
//! doc: spec
//! section: 27.3
//! title: a lambda body that returns an owned value and a borrow needs a written type
//! rule: A body that returns an owned value on one path and a borrow on another is a compile error that asks for a type
//! cites: 27.3
//! expect: reject
//! diagnostic: owned
//! issue: 11640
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
    using var b := new Item(1);
    var f := lambda(fresh: bool) => do
      if fresh then
        return new Item(2);
      end;
      return b;
    end;
    Console.WriteLine(f(false).N);
  end Main;
end Program;
