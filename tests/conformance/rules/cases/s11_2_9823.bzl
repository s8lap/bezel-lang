//! case: s11_2_9823
//! doc: spec
//! section: 11.2
//! title: a widened double? implementation on a generic class receives the caller's double
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 12.1, 7.2
//! expect: run
//! output: e1.5
//! issue: 10815
//! notes: Harvested from rev-m123 (the #10815 review). The implementing class is generic, so the
//!   interface slot is reached through the itable; §11.2 rule 1 admits the widening and §12 dispatch
//!   must hand the implementation the caller's value, not a reinterpretation of its bytes. Trace:
//!   q.M(1.5) reaches E<string>.M with x = 1.5, whose shortest round-trip rendering is 1.5 (stdlib
//!   §2.18), so it returns "e1.5".
module Conf;

public interface I
  method M(x: double): string;
end I;

public class E<U>: I
  public constructor() end constructor;
  public method M(x: double?): string
    if x = null then return "null"; end if;
    return "e" + x!.ToString();
  end M;
end E;

public class Program
  public static method Main()
    var q: I := new E<string>();
    Console.WriteLine(q.M(1.5));
  end Main;
end Program;
