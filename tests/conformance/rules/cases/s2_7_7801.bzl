//! case: s2_7_7801
//! doc: spec
//! section: 2.7
//! title: this is not available in a static method, so Math.Min over this there is rejected (#10199)
//! rule: a static body has no `this`
//! cites: 2.7, 12.3
//! expect: reject
//! diagnostic: this
module Conf;

public class Node: IComparable<Node>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(other: Node): int => this.K - other.K;
  public static method Lo(other: Node): int => Math.Min(this, other).K;
end Node;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
