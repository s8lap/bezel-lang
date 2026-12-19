//! case: s11_2_9825
//! doc: spec
//! section: 11.2
//! title: a class that widens a parameter on each of two interfaces receives the caller's value on both
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 12.1
//! expect: run
//! output: m3,n4
//! issue: 10815
//! notes: Harvested from rev-m123 (the #10815 review). The implementing class is generic, so the
//!   interface slot is reached through the itable; §11.2 rule 1 admits the widening and §12 dispatch
//!   must hand the implementation the caller's value, not a reinterpretation of its bytes. One itable
//!   slot per interface. Trace: a.M(3) returns "m3" and b.N(4) returns "n4", joined by a comma.
module Conf;

public interface I1
  method M(x: int): string;
end I1;

public interface I2
  method N(x: int): string;
end I2;

public class E<U>: I1, I2
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "null"; end if;
    return "m" + x!.ToString();
  end M;
  public method N(x: int?): string
    if x = null then return "null"; end if;
    return "n" + x!.ToString();
  end N;
end E;

public class Program
  public static method Main()
    var a: I1 := new E<string>();
    var b: I2 := new E<string>();
    Console.WriteLine(a.M(3) + "," + b.N(4));
  end Main;
end Program;
