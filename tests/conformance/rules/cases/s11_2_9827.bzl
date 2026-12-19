//! case: s11_2_9827
//! doc: spec
//! section: 11.2
//! title: a widened implementation of a generic-record parameter receives the caller's record
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the
//!   implementation accepts more inputs than the interface promises to pass)
//! cites: 11.2, 12.1, 9.1
//! expect: run
//! output: e9
//! issue: 10815
//! notes: Harvested from rev-m123 (the #10815 review). The implementing class is generic, so the
//!   interface slot is reached through the itable; §11.2 rule 1 admits the widening and §12 dispatch
//!   must hand the implementation the caller's value, not a reinterpretation of its bytes. The
//!   parameter is a generic record R<int>, widened to R<int>?. Trace: q.M(new R<int>(9)) reaches
//!   E<string>.M with x.V = 9 and returns "e9".
module Conf;

public record R<T>
  public V: T;
  public constructor(v: T) V := v; end constructor;
end R;

public interface I
  method M(x: R<int>): string;
end I;

public class E<U>: I
  public constructor() end constructor;
  public method M(x: R<int>?): string => "e" + x!.V.ToString();
end E;

public class Program
  public static method Main()
    var q: I := new E<string>();
    Console.WriteLine(q.M(new R<int>(9)));
  end Main;
end Program;
