//! case: s11_2_9832
//! doc: spec
//! section: 11.2
//! title: an interface call runs the class's public method, not a base class's private one of the same name
//! rule: A member matches an interface member when it is declared `public`, has the same name,
//!   the same arity (parameter count)
//! cites: 12.2, 14.2
//! expect: run
//! output: 2
//!   2
//!   2
//! issue: 10989
module Conf;
import System;
public class Base
  public N: int;
  public constructor(n: int) this.N := n; end constructor;
  private method CompareTo(other: Item): int => other.N - this.N;
  public method Use(o: Item): int => this.CompareTo(o);
end Base;
public class Item: Base, IComparable<Item>
  public constructor(n: int) base(n); end constructor;
  public method CompareTo(other: Item?): int
    if other = null then return 1; end if;
    return this.N - other.N;
  end CompareTo;
end Item;
public class Program
  public static method Cmp<Q>(a: Q, b: Q): int where Q: IComparable<Q> => a.CompareTo(b);
  public static method Main(): int
    using var x := new Item(3);
    using var y := new Item(1);
    var i: IComparable<Item> := x;
    Console.WriteLine(i.CompareTo(y));
    Console.WriteLine(Cmp(x, y));
    Console.WriteLine(x.CompareTo(y));
    return 0;
  end Main;
end Program;
