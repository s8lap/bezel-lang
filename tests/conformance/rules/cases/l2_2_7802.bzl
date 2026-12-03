//! case: l2_2_7802
//! doc: stdlib
//! section: 2.2
//! title: Math.Min over this and a same-class argument is rejected: IComparable of another type only
//! rule: public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//! cites: 2.2
//! expect: reject
//! diagnostic: IComparable
module Conf;

public class Other: IComparable<Other>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(o: Other): int => this.K - o.K;
end Other;

public class Node: IComparable<Other>
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method CompareTo(o: Other): int => this.K - o.K;
  public method Lo(other: Node): int => Math.Min(this, other).K;
end Node;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
