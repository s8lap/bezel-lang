//! case: l2_2_9966
//! doc: stdlib
//! section: 2.2
//! title: Math.Min over a class whose generic base declares CompareTo calls it
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 14.1
//! expect: run
//! output: 3
//! issue: 10008
//! notes: Harvested from the rv-10019 review (probe p01).
module Conf;
public class B2<T>: IComparable<T>
  public method CompareTo(other: T): int => 0;
end B2;
public class Item2: B2<Item2>
  public A: int;
  public constructor(a: int) this.A := a; end constructor;
end Item2;
public class Program
  public static method Main(): int
    using var x := new Item2(3);
    using var y := new Item2(1);
    var m := Math.Min(x, y);
    Console.WriteLine(m.A.ToString());
    return 0;
  end Main;
end Program;
