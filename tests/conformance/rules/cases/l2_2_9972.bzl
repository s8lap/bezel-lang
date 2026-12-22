//! case: l2_2_9972
//! doc: stdlib
//! section: 2.2
//! title: Math.Min in a generic method orders a generic class by its own field layout
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 14.1
//! expect: run
//! output: 1
//!   1
//! issue: 10905
//! notes: Harvested from the rv-10019 review.
module Conf;
public class C<U>: IComparable<C<U>>
  public T0: U;
  public A: int;
  public constructor(t: U, a: int) this.T0 := t; this.A := a; end constructor;
  public method CompareTo(other: C<U>): int => this.A - other.A;
end C;
public class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
end G;
public class Program
  public static method Main(): int
    using var x := new C<long>(7L, 3);
    using var y := new C<long>(8L, 1);
    Console.WriteLine(G.Lo(x, y).A.ToString());
    Console.WriteLine(G.Lo(y, x).A.ToString());
    return 0;
  end Main;
end Program;
