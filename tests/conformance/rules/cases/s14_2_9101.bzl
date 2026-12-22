//! case: s14_2_9101
//! doc: spec
//! section: 14.2
//! title: naming the base as the type argument satisfies the base's own conformance
//! rule: 1. T is a class that lists I (or any interface extending I) in its inheritance clause,
//!   that inherits from a class which conforms to I, or that conforms implicitly
//! cites: 14.2
//! expect: run
//! output: 1
//! notes: r49-10914 candidate base_named_explicitly.
module Conf;
import System;
interface IMake<T>
  method Self(): T;
end IMake;
class B: IMake<B>
  public V: int := 1;
  private Other: B?;
  public method Link(o: B)
    this.Other := o;
  end Link;
  public method Self(): B
    return this.Other ?? this;
  end Self;
end B;
class D: B
  public S: string := "hello-from-D";
end D;
public class Program
  static method F<T>(x: T): T where T: IMake<T>
    return x.Self();
  end F;
  public static method Main(): int
    using var plain := new B();
    using var d := new D();
    d.Link(plain);
    var r := F<B>(d);
    Console.WriteLine(r.V);
    return 0;
  end Main;
end Program;
