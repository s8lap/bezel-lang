//! case: s22_6_9602
//! doc: spec
//! section: 22.6
//! title: a long-typed argument makes the long constructor the one exact match at T := double
//! rule: An exact match is the only relation that distinguishes one applicable candidate from
//!   another at an argument position
//! cites: 22.6, 5.2
//! expect: run
//! stdout: long
//! notes: Harvested from rev-m104 (c2_cast_remedy_admits; #10548). Accepting twin of the ambiguity
//!   case: the explicit long(5) argument has static type long.
module Conf;
// trace: At Box<double> the constructors are (v: double) and (v: long). The argument long(5) has
//   static type long: for (v: long) it is an exact match; for (v: double) it requires an
//   implicit conversion. Exact match distinguishes the two, so (v: long) is chosen: Which
//   becomes "long", printed.
public class Box<T>
  public Which: string := "";
  public constructor(v: T) Which := "T"; end constructor;
  public constructor(v: long) Which := "long"; end constructor;
end Box;
public class Program
  public static method Main(): int
    using var a := new Box<double>(long(5));
    Console.WriteLine(a.Which);
    return 0;
  end Main;
end Program;
