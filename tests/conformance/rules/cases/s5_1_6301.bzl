//! case: s5_1_6301
//! doc: spec
//! section: 5.1
//! title: a base chain call into a generic base binds a formal a string does not convert to
//! rule: A value of one type implicitly converts to another when no programmer-visible information is lost
//! cites: 5.1, 3.6, 12.8, 14.2
//! expect: reject
//! diagnostic: is not implicitly convertible
//! notes: rvm-11375 probes/B01_base_string_at_V.
//!   The generic base's formal is the type parameter `V`, and no implicit
//!   conversion carries a `string` to it, so the `base("didx")` chain call
//!   is refused at the binding.

module Conf;
import System;
public class VB<T>
  public v: T;
  public constructor(a: T) v := a; end constructor;
end VB;
public class E<V>: VB<V>
  public constructor() base("didx"); end constructor;
end E;
public class Program
  public static method Main(): int
    using var e := new E<int>();
    Console.WriteLine($"{e.v}");
    return 0;
  end Main;
end Program;
