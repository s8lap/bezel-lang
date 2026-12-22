//! case: s11_2_9834
//! doc: spec
//! section: 11.2
//! title: an internal CompareTo of a base class in another module does not order the derived class
//! rule: A member matches an interface member when it is declared `public`, has the same name,
//!   the same arity (parameter count)
//! cites: 12.2, 13.4
//! expect: run
//! output: 1
//!   3
//!   123
//! notes: The internal member is invisible at Item, so Item declares a distinct public one, which
//!   is the only match for the interface.
module Conf;
import Shapes;
import System;
import System.Collections;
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
