//! case: s22_3_9000
//! doc: spec
//! section: 22.3
//! title: a ref call of a function field read through a class-bound type parameter is admitted
//! rule: The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3, 14.2
//! expect: run
//! output: 8
//! notes: Harvested from the rv-9984 review (probe h04).
module Conf;
public class Bx<T>
  public F: ((ref T) -> int)? := null;
end Bx;
public class Program
  static method Inc(ref x: int): int
    x := x + 1;
    return x;
  end Inc;
  static method Use<U>(b: U): int where U: Bx<int>
    var a := 7;
    return b.F!(ref a);
  end Use;
  public static method Main(): int
    using var b := new Bx<int>();
    b.F := Inc;
    Console.WriteLine(Use<Bx<int>>(b));
    return 0;
  end Main;
end Program;
