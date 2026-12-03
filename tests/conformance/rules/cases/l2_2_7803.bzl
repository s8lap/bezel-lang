//! case: l2_2_7803
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over an argument and this in a comparable class pick the smaller and larger
//! rule: public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//! cites: 2.2
//! expect: run
//! stdout: 3 5
module Conf;

public class Node: IComparable<Node>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Node): int => this.K - other.K;
  public method Lo(other: Node): int => Math.Min(other, this).K;
  public method Hi(other: Node): int => Math.Max(other, this).K;
end Node;

public class Program
  public static method Main(): int
    using var x := new Node(3);
    using var y := new Node(5);
    Console.WriteLine(x.Lo(y).ToString() + " " + x.Hi(y).ToString());
    return 0;
  end Main;
end Program;
