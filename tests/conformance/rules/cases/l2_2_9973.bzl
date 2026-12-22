//! case: l2_2_9973
//! doc: stdlib
//! section: 2.2
//! title: Math.Min accepts a generic base whose CompareTo takes a nullable parameter
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 14.1
//! expect: run
//! output: 1
//!   3
//!   2
//! issue: 10906
//! notes: Harvested from the rv-10019 review (probe p15).
module Conf;
public interface IHasK
  method K(): int;
end IHasK;
public class B<K1>: IComparable<K1> where K1: IHasK
  public V: int;
  public method CompareTo(other: K1?): int
    if other is null then return 1; end;
    return this.V - other.K();
  end CompareTo;
end B;
public class Item: B<Item>, IHasK
  public A: int;
  public constructor(a: int) this.A := a; this.V := a; end constructor;
  public method K(): int => this.A;
end Item;
public class Program
  public static method Main(): int
    using var x := new Item(3);
    using var y := new Item(1);
    using var z := new Item(2);
    Console.WriteLine(Math.Min(x, y).A.ToString());
    Console.WriteLine(Math.Max(y, x).A.ToString());
    Console.WriteLine(Math.Clamp(x, y, z).A.ToString());
    return 0;
  end Main;
end Program;
