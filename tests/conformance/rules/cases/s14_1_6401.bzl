//! case: s14_1_6401
//! doc: spec
//! section: 14.1
//! title: a method reference to an interface's member takes the member's substituted signature
//! rule: An instantiation of a generic declaration is the constructed type or constructed
//!   member obtained by substituting type arguments for its type parameters …
//! cites: 14.1, 27.6, 7.7
//! expect: run
//! output: 5000000000
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program L01B, trimmed to
//!   the interface, the class that implements it and the call. The interface
//!   declares B(x: T): T? and the class implements it at long; the reference
//!   `i.B` is the constructed member B(x: long): long?, so the call returns the
//!   present value it was given and the `??` keeps it, printing 5000000000
//!   rather than the fallback 1.
module Conf;

public interface IFn<T>
  method B(x: T): T?;
end IFn;

public class FL: IFn<long>
  public method B(x: long): long? => x;
end FL;

public class Program
  public static method Main()
    using var k := new FL();
    var i: IFn<long> := k;
    var v: long := 5000000000L;
    var w: long := 1L;
    var f := i.B;
    Console.WriteLine($"{f(v) ?? w}");
  end Main;
end Program;
