module virtV_new_string_lib;
public class Cmp
  public static method Diff(a: int, b: int): int => a - b;
end Cmp;
public class Box<T>: IComparable<Box<T>>
  public V: int;
  public X: T;
  public W: int;
  public constructor(x: T, v: int) this.X := x; this.V := v; this.W := v; end constructor;
  public virtual method P(): int => Cmp.Diff(this.V, 0);
  public method CompareTo(other: Box<T>): int => Cmp.Diff(this.P(), other.P());
end Box;
