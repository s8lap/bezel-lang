//! case: s39_1_7983
//! doc: spec
//! section: 39.1
//! title: a function value that captures no borrow adds none to its `ref` argument
//! rule: Where a function value is invoked, the receiver is the function value, which contributes its source set
//! cites: 39.1, 39.2
//! expect: run
//! output: disposed 1
//!   5
//!   disposed 4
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

public record View(It: Item, K: int);

public class Program
  static method Eat(owned x: Item): int
    return x.N;
  end Eat;

  static method Go(y: Item): int
    var x := new Item(1);
    var v := new View(y, 0);
    var k := 7;
    var set := lambda(ref r: View) => do r := r with (K := k); end;
    set(ref v);
    var n := Eat(move x);
    return n + v.It.N;
  end Go;

  public static method Main()
    using var y := new Item(4);
    Console.WriteLine(Go(y));
  end Main;
end Program;
