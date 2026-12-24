module d_first_z_string_lib;
public class Cmp
  public static method Diff(a: int, b: int): int => a - b;
end Cmp;
public class Bs<T>
  public Z: int;
  public X: T;
  public constructor(x: T) this.X := x; this.Z := 5; end constructor;
end Bs;
public class D<U>: Bs<U>
  public V: int;
  public constructor(x: U) base(x); this.V := 7; end constructor;
  public method Get(): int => Cmp.Diff(this.Z, 0);
end D;
public class F
  public static method Make(): owned D<string> => new D<string>("q");
end F;
