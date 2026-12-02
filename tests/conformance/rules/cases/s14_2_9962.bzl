//! case: s14_2_9962
//! doc: spec
//! section: 14.2
//! title: a call through a bound whose generic ancestor fixes Get at int does not admit a bool argument
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: reject
//! diagnostic: argument
//! issue: 10063
//! notes: Harvested from the #10063 review (rev-c42). Skipped by the brief: defect_p3b_must_reject (the unsubstituted-result defect, not decided here).
module Conf;
// trace: T's surface holds IB's Get(string) and the ancestor's IA<int>.Get(n: int). A bool argument is applicable to neither, so no overload applies and the call is rejected.

public interface IA<U>
  method Get(n: U): U;
end IA;

public interface IB: IA<int>
  method Get(s: string): string;
end IB;

public class Impl: IB
  public constructor() end constructor;
  public method Get(n: int): int
    return n + 1;
  end Get;
  public method Get(s: string): string
    return s + "!";
  end Get;
end Impl;

public class Prog
  public static method D<T>(e: T): string where T: IB
    return e.Get(true);
  end D;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
