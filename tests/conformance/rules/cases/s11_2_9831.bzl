//! case: s11_2_9831
//! doc: spec
//! section: 11.2
//! title: a non-generic class widening a generic-interface parameter receives the caller's value
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 14.2
//! expect: run
//! output: e7
//! issue: 10815
//! notes: Harvested from rev-m123 (control, green before and after the #10815 fix): the shared itable
//!   reaches a non-generic implementer through the §11.2 thunk. Trace: q.M(7) returns "e7".
module Conf;

public interface I<T>
  method M(x: T): string;
end I;

public class E: I<int>
  public constructor() end constructor;
  public method M(x: int?): string
    if x = null then return "null"; end if;
    return "e" + x!.ToString();
  end M;
end E;

public class Program
  public static method Main()
    var q: I<int> := new E();
    Console.WriteLine(q.M(7));
  end Main;
end Program;
