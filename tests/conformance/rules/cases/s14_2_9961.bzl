//! case: s14_2_9961
//! doc: spec
//! section: 14.2
//! title: a member reached through two bounds that share an ancestor interface is one member, not an ambiguity
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: run
//! stdout: x!2b
//! issue: 10063
//! notes: Harvested from the #10063 review (rev-c42). The diamond: the shared ancestor must not be counted twice.
module Conf;
// trace: T: IB, IC; both extend IA, which is one interface, so IA.Get(int) is one member however it is reached. Get("x") = "x!"; Get(1) = 2 whose ToString is "2"; Get(true) = "b". The line is x!2b.

public interface IA
  method Get(n: int): int;
end IA;

public interface IB: IA
  method Get(s: string): string;
end IB;

public interface IC: IA
  method Get(b: bool): string;
end IC;

public class Impl: IB, IC
  public constructor() end constructor;
  public method Get(n: int): int
    return n + 1;
  end Get;
  public method Get(s: string): string
    return s + "!";
  end Get;
  public method Get(b: bool): string
    return "b";
  end Get;
end Impl;

public class Prog
  public static method D<T>(e: T): string where T: IB, IC
    return e.Get("x") + e.Get(1).ToString() + e.Get(true);
  end D;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
