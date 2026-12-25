//! case: s14_1_6402
//! doc: spec
//! section: 14.1
//! title: a method reference to a generic class's interface member takes the substituted signature
//! rule: An instantiation of a generic declaration is the constructed type or constructed
//!   member obtained by substituting type arguments for its type parameters …
//! cites: 14.1, 27.6, 7.7, 11.2
//! expect: run
//! output: 5000000000
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program L02B, trimmed to
//!   the interface, the generic class that implements it and the call. The
//!   interface declares B(x: T): T? and the generic class implements it at its own
//!   type parameter; at the instantiation Fn<long> the member is the constructed
//!   member B(x: long): long?, so the reference `i.B` takes that signature and the
//!   call returns the present value it was given, printing 5000000000 rather
//!   than the fallback 1.
module Conf;

public interface IFn<T>
  method B(x: T): T?;
end IFn;

public class Fn<T>: IFn<T>
  public method B(x: T): T? => x;
end Fn;

public class Program
  public static method Main()
    using var k := new Fn<long>();
    var i: IFn<long> := k;
    var v: long := 5000000000L;
    var w: long := 1L;
    var f := i.B;
    Console.WriteLine($"{f(v) ?? w}");
  end Main;
end Program;
