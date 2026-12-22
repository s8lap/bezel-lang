//! case: s22_3_9010
//! doc: spec
//! section: 22.3
//! title: a field read through a bound type parameter can be passed by ref to a method
//! rule: The argument's static type must be exactly the parameter's referent type.
//! cites: 22.3, 14.2
//! expect: run
//! output: 5
//! issue: 10878
//! notes: Harvested from the rv-9984 review (probe j15).
module Conf;
public class Bv<T>
  public V: T;
  public constructor(v: T)
    V := v;
  end constructor;
end Bv;
public class Program
  static method Tk(ref x: int): int => x;
  static method Use<U>(b: U): int where U: Bv<int>
    return Tk(ref b.V);
  end Use;
  public static method Main(): int
    using var b := new Bv<int>(5);
    Console.WriteLine(Use<Bv<int>>(b));
    return 0;
  end Main;
end Program;
