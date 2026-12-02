//! case: s22_6_9928
//! doc: spec
//! section: 22.6
//! title: a call through two bounds is rejected when no bound's member accepts the argument
//! rule: Applicability over the (substituted) signatures: parameter types under the implicit conversions
//! cites: 22.6, 14.2, 5.1
//! expect: reject
//! diagnostic: is applicable to these arguments
//! issue: 10064
//! notes: Harvested by R44 h09 from the c35c review probe; verdict traced from the cited sentence.
module Conf;
// trace: E: IA<int>, IB<string>. e.Get(1.5): IA<int>.Get(int) needs double to int and IB<string>.Get(string) needs double to string; neither is an implicit conversion (5.1), so no candidate is applicable. With the argument 1 the same file compiles (case c35a).

public interface IA<T>  method Get(v: T): int;  end IA;
public interface IB<U>  method Get(v: U): int;  end IB;
public class Impl: IA<int>, IB<string>
  public constructor() end constructor;
  public method Get(v: int): int return v + 100; end Get;
  public method Get(v: string): int return v.Length; end Get;
end Impl;
public class Prog
  static method D<E>(e: E): string where E: IA<int>, IB<string>
    return e.Get(1.5).ToString();
  end D;
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
