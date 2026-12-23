module Lib;
public interface IHasK
  method K(): int;
end IHasK;
public class Pb<K1> where K1: IHasK
  public N: int;
  public constructor(n: int) this.N := n; end constructor;
  internal method CompareTo(other: K1): int => other.K() - this.N;
  public method Use(o: K1): int => this.CompareTo(o);
end Pb;
public class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, a: Q, b: Q): Q where Q: IComparable<Q> => Math.Clamp(v, a, b);
end G;
