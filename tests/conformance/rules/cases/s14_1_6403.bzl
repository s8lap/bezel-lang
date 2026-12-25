//! case: s14_1_6403
//! doc: spec
//! section: 14.1
//! title: a method reference to a member whose parameter is T? keeps the nullable parameter
//! rule: An instantiation of a generic declaration is the constructed type or constructed
//!   member obtained by substituting type arguments for its type parameters …
//! cites: 14.1, 27.6, 7.2, 7.3
//! expect: run
//! output: FalseTrue
//! issue: 10987
//! notes: Harvested from the rv-10987 review's harvest list, program L01C, trimmed to
//!   the interface, the class that implements it and the two calls. The interface
//!   declares C(x: T?): string; substituting the type argument long for T gives
//!   the constructed member C(x: long?): string, so the reference `i.C` takes a
//!   nullable parameter and the null argument reaches the callee as null. The
//!   callee reports whether its parameter is null, so the call with a value
//!   prints False and the call with null prints True.
module Conf;

public interface IFn<T>
  method C(x: T?): string;
end IFn;

public class FL: IFn<long>
  public method C(x: long?): string => $"{(x is null)}";
end FL;

public class Program
  public static method Main()
    using var k := new FL();
    var i: IFn<long> := k;
    var v: long := 5000000000L;
    var f := i.C;
    Console.WriteLine(f(v) + f(null));
  end Main;
end Program;
