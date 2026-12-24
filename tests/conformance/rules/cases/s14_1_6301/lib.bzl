module vxw_v_string_sort_lib;
public class Cmp
  public static method Diff(a: int, b: int): int => a - b;
end Cmp;
public class Box<T>: IComparable<Box<T>>
  public V: int;
  public X: T;
  public B: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; this.B := 9 - v; end constructor;
  public method CompareTo(other: Box<T>): int => Cmp.Diff(this.V, other.V);
end Box;
