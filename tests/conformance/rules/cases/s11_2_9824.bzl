//! case: s11_2_9824
//! doc: spec
//! section: 11.2
//! title: a widened generic-interface implementation (I<int>) in a generic class receives the caller's
//!   int
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 12.1, 14.2
//! expect: run
//! output: e11
//! issue: 10815
//! notes: Harvested from rev-m123 (the #10815 review). The implementing class is generic, so the
//!   interface slot is reached through the itable; §11.2 rule 1 admits the widening and §12 dispatch
//!   must hand the implementation the caller's value, not a reinterpretation of its bytes. The
//!   interface here is itself generic, I<T> at T = int. Trace: q.M(11) returns "e11".
module Conf;

public interface I<T>
  method M(x: T): string;
end I;

public class E<U>: I<int>
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "null"; end if;
    return "e" + x!.ToString();
  end M;
end E;

public class Program
  public static method Main()
    var q: I<int> := new E<string>();
    Console.WriteLine(q.M(11));
  end Main;
end Program;
