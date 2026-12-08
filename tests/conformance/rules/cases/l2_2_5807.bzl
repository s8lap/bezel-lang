//! case: l2_2_5807
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max at an explicit interface type argument that extends IComparable
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise;
//!   `Max(a, b)` returns `a` when `a.CompareTo(b) >= 0` and `b` otherwise
//! cites: 2.2, 14.2, 14.5
//! expect: run
//! output: 6
//!   7
//! notes: IFoo extends IComparable<IFoo>, so an interface conforms (14.2 rule 3) and
//!   the explicit <IFoo> satisfies the bound; Node implements IFoo and
//!   converts to the IFoo parameters. V: n1 = 7, n2 = 6. Min<IFoo>(n1, n2):
//!   n1.CompareTo(n2) = 7 - 6 = 1 > 0, so b = n2, Key 6. Max<IFoo>(n1, n2):
//!   1 >= 0, a = n1, Key 7.
module Conf;
public interface IFoo: IComparable<IFoo>
  method Key(): int;
end IFoo;
public class Node: IFoo
  public V: int;
  public constructor(v: int) this.V := v; end constructor;
  public method Key(): int => this.V;
  public method CompareTo(other: IFoo): int => this.V - other.Key();
end Node;
public class Program
  public static method Main(): int
    using var n1 := new Node(7);
    using var n2 := new Node(6);
    Console.WriteLine(Math.Min<IFoo>(n1, n2).Key().ToString());
    Console.WriteLine(Math.Max<IFoo>(n1, n2).Key().ToString());
    return 0;
  end Main;
end Program;
