//! case: s14_2_9989
//! doc: spec
//! section: 14.2
//! title: a CompareTo call through a type parameter reaches the member inherited from a generic base
//! rule: that inherits from a class which conforms to
//! cites: 14.2, 14.1
//! expect: run
//! output: 2\n-2
//! notes: Trace: Item inherits IComparable<Item> from B<long, Item>; CompareTo returns this.V - other.K(): 3-1 = 2 and 1-3 = -2.
module Conf;
import System;
import System.Collections.Generic;

public interface IHasK
  method K(): int;
end IHasK;
public class B<X0, K1>: IComparable<K1> where K1: IHasK
  public T0: X0;
  public V: int;
  public constructor(t: X0) this.T0 := t; end constructor;
  public method CompareTo(other: K1): int => this.V - other.K();
end B;
public class Item: B<long, Item>, IHasK
  public A: int;
  public constructor(a: int) base(77L); this.A := a; this.V := a; end constructor;
  public method K(): int => this.A;
end Item;
public class G
  public static method Cmp<Q>(a: Q, b: Q): int where Q: IComparable<Q> => a.CompareTo(b);
end G;
public class Program
  public static method Main(): int
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
    Console.WriteLine(G.Cmp(x, y).ToString());
    Console.WriteLine(G.Cmp(y, x).ToString());
    return 0;
  end Main;
end Program;
