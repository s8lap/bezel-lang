//! case: l2_2_7804
//! doc: stdlib
//! section: 2.2
//! title: Math.Clamp over this in a class that is IComparable of itself and implements another interface
//! rule: public static method Clamp<T>(value: T, low: T, high: T): T where T: IComparable<T>;
//! cites: 2.2
//! expect: run
//! stdout: 4
module Conf;

public interface IFoo
  method Foo(): int;
end IFoo;

public class Node: IComparable<Node>, IFoo
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Node): int => this.K - other.K;
  public method Foo(): int => K;
  public method Cl(lo: Node, hi: Node): int => Math.Clamp(this, lo, hi).Foo();
end Node;

public class Program
  public static method Main(): int
    using var x := new Node(3);
    using var lo := new Node(4);
    using var hi := new Node(6);
    Console.WriteLine(x.Cl(lo, hi).ToString());
    return 0;
  end Main;
end Program;
