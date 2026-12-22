//! case: s11_2_9833
//! doc: spec
//! section: 11.2
//! title: a base class's private CompareTo does not order the collection; the class's own does
//! rule: A member matches an interface member when it is declared `public`, has the same name,
//!   the same arity (parameter count)
//! cites: 12.2
//! expect: run
//! output: 1
//!   3
//!   123
//! notes: Math.Min, Math.Max and Sorted order by the public method that matches the interface.
module Conf;
import System;
import System.Collections;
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
  public static method Main(): int
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
    Console.WriteLine(Math.Min(x, y).N);
    Console.WriteLine(Math.Max(x, y).N);
    var items := new Array<Item>();
    items.Add(x);
    items.Add(y);
    items.Add(z);
    using var sorted := items.Sorted();
    Console.WriteLine(sorted[0].N.ToString() + sorted[1].N.ToString() + sorted[2].N.ToString());
    return 0;
  end Main;
end Program;
