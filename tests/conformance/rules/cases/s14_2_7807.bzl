//! case: s14_2_7807
//! doc: spec
//! section: 14.2
//! title: a class-level bound with a method-level T: U reaches the class member at each call
//! rule: a `T`-typed value is usable in any `U`-typed position
//! cites: 14.2
//! expect: run
//! output: 7
//!   7
module Conf;

public class ShapeB
  public constructor() end constructor;
  public virtual method Area(): int return 1; end Area;
end ShapeB;
public class SqN: ShapeB
  public constructor() end constructor;
  public override method Area(): int return 7; end Area;
end SqN;

public class Box<U> where U: ShapeB
  public method Take(n: int): int return n; end Take;
  public method Go<T>(v: T): int where T: U
    return Take(v.Area());
  end Go;
end Box;

public class Program
  public static method Main()
    var b: Box<SqN> := new Box<SqN>();
    Console.WriteLine(b.Go(new SqN()));
    Console.WriteLine(b.Go(new SqN()));
  end Main;
end Program;
