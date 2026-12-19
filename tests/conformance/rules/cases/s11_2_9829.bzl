//! case: s11_2_9829
//! doc: spec
//! section: 11.2
//! title: a string parameter widened to string? on a generic class's interface implementation keeps its
//!   value
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 7.1
//! expect: run
//! output: ehi
//! issue: 10815
//! notes: Harvested from rev-m123 (control, green before and after the #10815 fix). A nullable
//!   reference is a plain pointer, so the widening changes no representation. Trace: q.M("hi") returns
//!   "e" + "hi".
module Conf;

public interface I
  method M(x: string): string;
end I;

public class E<U>: I
  public constructor() end constructor;
  public method M(x: string?): string
    if x = null then return "null"; end if;
    return "e" + x!;
  end M;
end E;

public class Program
  public static method Main()
    var q: I := new E<string>();
    Console.WriteLine(q.M("hi"));
  end Main;
end Program;
