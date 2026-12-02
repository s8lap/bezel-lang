//! case: s14_2_9969
//! doc: spec
//! section: 14.2
//! title: a generic method in the second bound loses to the non-generic first-bound overload at int
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: run
//! stdout: x2
//! issue: 10103
//! notes: Harvested from the #10103 review (rev-m78). Relies on 22.6's rule that a non-generic exact match outranks a generic one.
module Conf;
// trace: Get("x") applies only to IB.Get<U> (U = string) = "x". Get(1) applies to IA.Get(int) and IB.Get<int>; the non-generic exact match ranks first (22.6), so it is IA.Get = 2. The line is x2.

public interface IA
  method Get(n: int): int;
end IA;

public interface IB
  method Get<U>(u: U): U;
end IB;

public class Impl: IA, IB
  public method Get(n: int): int
    return n + 1;
  end Get;
  public method Get<U>(u: U): U
    return u;
  end Get;
end Impl;

public class Prog
  public static method D<T>(e: T): string where T: IA, IB
    return e.Get("x") + e.Get(1).ToString();
  end D;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
