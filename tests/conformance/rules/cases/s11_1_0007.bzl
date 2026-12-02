//! case: s11_1_0007
//! doc: spec
//! section: 11.1
//! title: a generic forwarder's b?.Get(v) selects each IA<U> instantiation's own member
//! rule: applied once per obligation, each under its own instantiation's substitution
//! cites: 7.5, 14.5
//! expect: run
//! output: 7
//!   42
//!   -1
//!   7
//!   42
//! notes: Harvested from rev-m89 (#10136). Admitting twin of the generic-forwarder shape; the two instantiations are told apart by stdout.
module Conf;
// trace: Impl is well-formed (the two Get overloads differ in parameter type, sec 11.1). Via<string>(s,"x"): b non-null, so b?.Get(v) performs the access (7.5); the IA<string> obligation is met by Get(string) = 7. Via<int>(i,3): Get(int) = 42. Via<string>(null,"x"): the access is skipped, null ?? -1 = -1. s?.Get("q") = 7, i?.Get(1) = 42.
public interface IA<T>
  method Get(v: T): int;
end IA;

public class Impl: IA<int>, IA<string>
  public constructor()
  end constructor;

  public method Get(v: int): int
    return 42;
  end Get;

  public method Get(v: string): int
    return 7;
  end Get;
end Impl;

public class Prog
  public static method Via<U>(b: IA<U>?, v: U): int
    return b?.Get(v) ?? -1;
  end Via;

  public static method Main()
    using var a := new Impl();
    var s: IA<string> := a;
    var i: IA<int> := a;
    var n: IA<string>? := null;
    Console.WriteLine(Prog.Via<string>(s, "x").ToString());
    Console.WriteLine(Prog.Via<int>(i, 3).ToString());
    Console.WriteLine(Prog.Via<string>(n, "x").ToString());
    Console.WriteLine((s?.Get("q") ?? 0).ToString());
    Console.WriteLine((i?.Get(1) ?? 0).ToString());
  end Main;
end Prog;
