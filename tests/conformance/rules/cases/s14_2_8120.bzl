//! case: s14_2_8120
//! doc: spec
//! section: 14.2
//! title: Math.Min inside a generic body over operands of a type parameter bounded by IComparable runs
//! rule: **T is a type parameter** whose constraints guarantee conformance to I
//! cites: 14.2, 14.5
//! expect: run
//! stdout: 1 2
module Conf;

public class Node: IComparable<Node>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Node): int => this.K - other.K;
end Node;

public class G
  public static method Lo<T>(a: T, b: T): T where T: IComparable<T> => Math.Min(a, b);
end G;

public class Program
  public static method Main(): int
    using var x := new Node(3);
    using var y := new Node(1);
    Console.WriteLine(G.Lo(x, y).K.ToString() + " " + G.Lo(4, 2).ToString());
    return 0;
  end Main;
end Program;
