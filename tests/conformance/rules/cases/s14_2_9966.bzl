//! case: s14_2_9966
//! doc: spec
//! section: 14.2
//! title: a generic body that returns a single bound's member call lowers and runs
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2
//! expect: run
//! stdout: 2
//! issue: 10103
//! notes: Harvested from the #10103 review (rev-m78). The single-bound twin of the issue's two-bound repro.
module Conf;
// trace: T: IA so e.Get(1) is IA.Get(int) with the argument 1, returning 1 + 1 = 2.

public interface IA
  method Get(n: int): int;
end IA;

public class Impl: IA
  public method Get(n: int): int
    return n + 1;
  end Get;
end Impl;

public class Prog
  public static method D<T>(e: T): int where T: IA
    return e.Get(1);
  end D;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
