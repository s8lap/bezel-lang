//! case: s14_2_9967
//! doc: spec
//! section: 14.2
//! title: a generic body that passes a bound member call as a call argument lowers and runs
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2
//! expect: run
//! stdout: 2
//! issue: 10103
//! notes: Harvested from the #10103 review (rev-m78). The call-argument position: the base arm refused to compile.
module Conf;
// trace: e.Get(1) = 2 is the argument of Take, which returns it unchanged: 2. On the base arm the compile stopped on an internal error for this legal program.

public interface IA
  method Get(n: int): int;
end IA;

public class Impl: IA
  public method Get(n: int): int
    return n + 1;
  end Get;
end Impl;

public class Prog
  public static method Take(n: int): int
    return n;
  end Take;

  public static method D<T>(e: T): int where T: IA
    return Take(e.Get(1));
  end D;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
