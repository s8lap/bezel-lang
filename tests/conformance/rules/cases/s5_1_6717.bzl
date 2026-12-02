//! case: s5_1_6717
//! doc: spec
//! section: 5.1
//! title: Math.Min<Node> over an IFoo-typed operand is refused: no implicit interface-to-class conversion
//! rule: **Reference conversions.** The following conversions are implicit
//! cites: 5.1, 14.5
//! expect: reject
//! diagnostic: implicit
//! issue: 10171
module Conf;

interface IFoo
  method Key(): int;
end IFoo;

class Node: IFoo, IComparable<Node>
  public V: int;
  public constructor(v: int) this.V := v; end constructor;
  public method Key(): int => this.V;
  public method CompareTo(other: Node): int => this.V - other.V;
end Node;

public class Program
  public static method Main(): int
    using var n0 := new Node(4);
    var f: IFoo := n0;
    Console.WriteLine(Math.Min<Node>(f, n0).V.ToString());
    return 0;
  end Main;
end Program;
