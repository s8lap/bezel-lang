//! case: s5_1_7801
//! doc: spec
//! section: 5.1
//! title: a nullable operand does not convert to the non-nullable Math.Min parameter: rejected (#10199)
//! rule: `T?` does not implicitly convert to `T`
//! cites: 5.1, 17.5
//! expect: reject
//! diagnostic: nullable
module Conf;

public class Node: IComparable<Node>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Node): int => this.K - other.K;
  public method Lo(other: Node?): int => Math.Min(this, other).K;
end Node;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
