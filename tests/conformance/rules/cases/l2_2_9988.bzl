//! case: l2_2_9988
//! doc: stdlib
//! section: 2.2
//! title: a written base type argument orders derived operands by the base CompareTo
//! rule: public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//! cites: 2.2, 5.1, 14.5
//! expect: run
//! output: 1\n2\n2
//! notes: Trace: T = Item is written and Leaf converts to Item. Min(x,y) is y (1); Clamp(x,y,z) with value 3 above high 2 gives 2; Clamp(z,y,x) with 2 in [1,3] gives 2.
module Conf;
import System;
import System.Collections.Generic;

public class Item: IComparable<Item>
  public A: int;
  public constructor(a: int) this.A := a; end constructor;
  public method CompareTo(other: Item): int => this.A - other.A;
end Item;
public class Leaf: Item
  public constructor(a: int) base(a); end constructor;
end Leaf;
public class Program
  public static method Main(): int
    using var x := new Leaf(3);
    using var y := new Leaf(1);
    Console.WriteLine(Math.Min<Item>(x, y).A.ToString());
    using var z := new Item(2);
    Console.WriteLine(Math.Clamp<Item>(x, y, z).A.ToString());
    Console.WriteLine(Math.Clamp<Item>(z, y, x).A.ToString());
    return 0;
  end Main;
end Program;
