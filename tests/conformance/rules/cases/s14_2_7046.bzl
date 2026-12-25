//! case: s14_2_7046
//! doc: spec
//! section: 14.2
//! title: a record type argument satisfies a `where T: value` constraint
//! rule: The `where` clause restricts the substitutions a type parameter accepts:
//!   ... `where T: value` | Non-nullable value types — records, enums, choices (§35),
//!   primitives, inline arrays (all forms), the unit type. ... A record is a value
//!   type.
//! cites: 14.2, 9, 9.1
//! expect: run
//! output: end
//! issue: 11068
//! notes: Harvested from the #11371 review's built-in-record family. The
//!   standard library declares `ExceptionInfo` as a `record`, and the `value` row
//!   admits records, so the substitution satisfies the constraint and the
//!   instantiation runs. The compiler refuses it (recorded divergence, issue
//!   11068).
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
public class Box<T> where T: value
end Box;
public class Program
  public static method Main(): int
    var b := new Box<ExceptionInfo>();
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
