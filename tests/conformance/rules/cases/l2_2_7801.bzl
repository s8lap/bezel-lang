//! case: l2_2_7801
//! doc: stdlib
//! section: 2.2
//! title: Math.Min over this and a same-class argument is rejected when the class is not IComparable of itself
//! rule: public static method Min<T>(a: T, b: T): T where T: IComparable<T>;
//! cites: 2.2
//! expect: reject
//! diagnostic: IComparable
module Conf;

public class Plain
  public K: int;
  public constructor(k: int) this.K := k; end constructor;
  public method Lo(other: Plain): int => Math.Min(this, other).K;
end Plain;

public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
