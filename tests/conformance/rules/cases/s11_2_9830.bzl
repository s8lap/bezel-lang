//! case: s11_2_9830
//! doc: spec
//! section: 11.2
//! title: an implementation that does not widen a generic-interface parameter keeps the exact value
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2
//! expect: run
//! output: e7
//! issue: 10815
//! notes: Harvested from rev-m123 (control, green before and after the #10815 fix). §11.2 rule 1 admits
//!   the widening but does not require it. Trace: q.M(7) returns "e7".
module Conf;

public interface I<T>
  method M(x: T): string;
end I;

public class E<U>: I<int>
  public constructor() end constructor;
  public method M(x: int): string => "e" + x.ToString();
end E;

public class Program
  public static method Main()
    var q: I<int> := new E<string>();
    Console.WriteLine(q.M(7));
  end Main;
end Program;
