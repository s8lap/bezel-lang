//! case: s14_2_9102
//! doc: spec
//! section: 14.2
//! title: a contravariant interface bound is not satisfied through the base conformance
//! rule: T conforms to I **exactly when** one of the following holds
//! cites: 14.2, 12.9
//! expect: reject
//! diagnostic: ISink
//! issue: 10914
//! notes: r49-10914 candidate in_parameter_refused; no listed rule names variance (ruling in the
//!   rv-10914 review).
module Conf;
import System;
interface ISink<in T>
  method Put(x: T): int;
end ISink;
class SB: ISink<SB>
  public method Put(x: SB): int => 5;
end SB;
class SD: SB
end SD;
public class Program
  static method K<T>(x: T): int where T: ISink<T>
    return x.Put(x);
  end K;
  public static method Main(): int
    using var c := new SD();
    Console.WriteLine(K(c));
    return 0;
  end Main;
end Program;
