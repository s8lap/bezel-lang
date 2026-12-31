//! case: s9_5_7981
//! doc: spec
//! section: 9.5
//! title: a `with` that replaces every borrow drops the sources of the source record
//! rule: The set of the source expression is left out only where the new values replace every field that can carry a borrow
//! cites: 9.5, 9.7, 39.2
//! expect: run
//! output: disposed 1
//!   1
//!   5
//!   disposed 3
//!   disposed 2
//! issue: 11637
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

public record Pair(A: Item, B: Item);

public class Program
  static method Eat(owned x: Item): int => x.N;

  public static method Main()
    var x := new Item(1);
    using var y := new Item(2);
    using var z := new Item(3);
    var p := new Pair(x, y);
    var q := p with (A := z, B := y);
    Console.WriteLine(Eat(move x));
    Console.WriteLine(q.A.N + q.B.N);
  end Main;
end Program;
