//! case: s14_2_6671
//! doc: spec
//! section: 14.2
//! title: a bound whose type argument is inferred from a temporal's own type
//! rule: `where T: IFoo` admits exactly the substitutions for which T
//!   conforms to `IFoo` per the rule above. Inside the generic
//!   body, T's surface includes IFoo's members, regardless of
//!   which conformance category T belongs to; the body cannot tell
//!   whether T was satisfied by a class, a record, an enum, an
//!   interface, a primitive, or another type parameter, and does
//!   not need to. ... The primitive and temporal types are
//!   intrinsically formattable (they behave as conforming
//!   implementations without declaring the interface)
//! cites: 14.2, 2.18
//! expect: run
//! stdout: accepted
module Conf;
// trace: A temporal is intrinsically formattable, so DateTime conforms to IFormattable; the bound admits exactly the substitutions that conform, so the call Q.F(DateTime.Parse) is admitted and prints accepted.
import System;

public class Q
  public static method F<T>(x: T): int where T: IFormattable
    Console.WriteLine("accepted");
    return 0;
  end F;
end Q;

public class Program
  public static method Main(): int
    return Q.F(DateTime.Parse("2020-01-01"));
  end Main;
end Program;
