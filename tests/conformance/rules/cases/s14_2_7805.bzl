//! case: s14_2_7805
//! doc: spec
//! section: 14.2
//! title: a nullable T? receiver under a class-level bound chain reaches the class member after a null test
//! rule: a `T`-typed value is usable in any `U`-typed position
//! cites: 14.2
//! expect: run
//! stdout: 7
module Conf;

public class ShapeB
  public constructor() end constructor;
  public virtual method Area(): int return 1; end Area;
end ShapeB;
public class SqN: ShapeB
  public constructor() end constructor;
  public override method Area(): int return 7; end Area;
end SqN;

public static class GN<U> where U: ShapeB
  public static method Take(n: int): int return n; end Take;
  public static method Interp<T>(v: T?): string where T: U
    if v <> null then return Take(v.Area()).ToString(); end if;
    return "n";
  end Interp;
end GN;

public class Program
  public static method Main()
    var s: SqN? := new SqN();
    Console.WriteLine(GN<SqN>.Interp(s));
  end Main;
end Program;
