module Shapes;

public class Base
  public N: int;
  public constructor(n: int) this.N := n; end constructor;
  internal method CompareTo(other: Base): int => other.N - this.N;
  public method Use(o: Base): int => this.CompareTo(o);
end Base;
