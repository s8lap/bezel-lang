//! case: s14_2_9965
//! doc: spec
//! section: 14.2
//! title: a generic body calls members of two bound interfaces, each with its own overloads
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: run
//! stdout: x!2101False
//! issue: 10103
//! notes: Harvested from the #10103 review (rev-m78). The issue's repro; the base arm reported an internal #2491 warning for the open body.
module Conf;
// trace: T's surface is the union of IB's and IA's Get overloads (22.6). Get("x") is IB.Get(string) = "x!"; Get(1) is IA.Get(int) = 2; Get(1L) is IA.Get(long) = 101; Get(true) is IB.Get(bool) = False. The line is x!2101False.

public interface IA
  method Get(n: int): int;
  method Get(n: long): long;
end IA;

public interface IB
  method Get(s: string): string;
  method Get(b: bool): bool;
end IB;

public class Impl: IA, IB
  public method Get(n: int): int
    return n + 1;
  end Get;
  public method Get(n: long): long
    return n + 100;
  end Get;
  public method Get(s: string): string
    return s + "!";
  end Get;
  public method Get(b: bool): bool
    return not b;
  end Get;
end Impl;

public class Prog
  public static method D<T>(e: T): string where T: IB, IA
    return e.Get("x") + e.Get(1).ToString() + e.Get(1L).ToString() + e.Get(true).ToString();
  end D;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
