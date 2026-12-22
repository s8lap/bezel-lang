//! case: s14_2_9104
//! doc: spec
//! section: 14.2
//! title: a class reaching IComparable<C> through a generic base satisfies the bound
//! rule: 1. T is a class that lists I (or any interface extending I) in its inheritance clause,
//!   that inherits from a class which conforms to I, or that conforms implicitly
//! cites: 14.2
//! expect: run
//! output: ok
//!   0
//! notes: The control of #10053 (r49-10914 candidate b2_item2), with SortedSet<T>'s own bound.
module Conf;
import System;
import System.Collections;
class B2<T>: IComparable<T>
  public method CompareTo(other: T): int => 0;
end B2;
class Item2: B2<Item2>
end Item2;
public class Program
  static method F<T>(x: T) where T: IComparable<T>
    Console.WriteLine("ok");
  end F;
  public static method Main(): int
    using var i := new Item2();
    F(i);
    var s := new SortedSet<Item2>();
    Console.WriteLine(s.Count);
    return 0;
  end Main;
end Program;
