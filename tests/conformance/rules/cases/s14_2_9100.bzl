//! case: s14_2_9100
//! doc: spec
//! section: 14.2
//! title: a derived class does not satisfy I<T> at itself through a base listing I<Base>
//! rule: T conforms to I **exactly when** one of the following holds
//! cites: 14.2, 12.9
//! expect: reject
//! diagnostic: IMake
//! issue: 10914
//! notes: r49-10914 candidate base_at_its_own_type_refused: D: B inherits IMake<B>, not IMake<D>;
//!   IMake declares T without in or out, so it is invariant (§12.9).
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
    var r: D := F<D>(d);
    Console.WriteLine(r.S);
    return 0;
  end Main;
end Program;
