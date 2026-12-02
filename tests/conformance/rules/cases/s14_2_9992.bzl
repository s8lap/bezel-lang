//! case: s14_2_9992
//! doc: spec
//! section: 14.2
//! title: a type parameter named like a built-in type is decided by its own constraints at a user bound
//! rule: **T is a type parameter** whose constraints guarantee conformance to I
//! cites: 14.2
//! expect: run
//! output: 1
//! issue: 10125
//! notes: Harvested from rev-m76 (c4); guards the #10125 fix against name-keyed built-in detection.
module Conf;
// trace: Guid here is Box's type parameter with `where Guid: IFoo`; rule 6 says it conforms to IFoo, so G<Guid> is admitted; Box<Impl> prints 1.
public interface IFoo
  method Id(): int;
end IFoo;
public class Util
  public method G<T>(): int where T: IFoo
    return 1;
  end G;
end Util;
public class Box<Guid> where Guid: IFoo
  public method Run(): int
    using var u := new Util();
    return u.G<Guid>();
  end Run;
end Box;
public class Impl: IFoo
  public method Id(): int
    return 1;
  end Id;
end Impl;
public class Program
  public static method Main(): int
    using var b := new Box<Impl>();
    Console.WriteLine(b.Run());
    return 0;
  end Main;
end Program;
