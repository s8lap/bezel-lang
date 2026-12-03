//! case: s14_2_7804
//! doc: spec
//! section: 14.2
//! title: a three-link bound chain ending in a class lets a T value call the class member (#10172)
//! rule: a `T`-typed value is usable in any `U`-typed position
//! cites: 14.2
//! expect: run
//! stdout: 77
module Conf;

public class ShapeB
  public constructor() end constructor;
  public virtual method Area(): int return 1; end Area;
end ShapeB;
public class SqN: ShapeB
  public constructor() end constructor;
  public override method Area(): int return 7; end Area;
end SqN;

public static class GN
  public static method Take(n: int): int return n; end Take;
  public static method Interp<T, U, V>(v: T): string where T: U where U: V where V: ShapeB
    return Take(v.Area()).ToString() + v.Area().ToString();
  end Interp;
end GN;

public class Program
  public static method Main()
    Console.WriteLine(GN.Interp<SqN, SqN, SqN>(new SqN()));
  end Main;
end Program;
