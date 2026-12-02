//! case: s14_2_9960
//! doc: spec
//! section: 14.2
//! title: a bound interface redeclaring an ancestor's overload contributes one member, not two
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to
//! cites: 14.2, 22.6
//! expect: run
//! stdout: x!2
//! issue: 10063
//! notes: Harvested from the #10063 review (rev-c42). The ancestor's Get(int) is redeclared in IB with the same signature and result, which 22.6's overload identity treats as one member.
module Conf;
// trace: T: IB, and IB extends IA; T's surface holds IB's members and IA's. The call e.Get("x") selects Get(string) = "x!"; e.Get(1) selects the one Get(int) (IA's and IB's redeclaration have the same signature, so it is one member) = 2. The line is x!2.

public interface IA
  method Get(n: int): int;
end IA;

public interface IB: IA
  method Get(n: int): int;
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
    return e.Get("x") + e.Get(1).ToString();
  end D;

  public static method Main()
    using var a := new Impl();
    Console.WriteLine(D<Impl>(a));
  end Main;
end Prog;
