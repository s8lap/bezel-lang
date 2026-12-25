//! case: s14_2_7045
//! doc: spec
//! section: 14.2
//! title: a record type argument does not satisfy a `where T: class` constraint
//! rule: The `where` clause restricts the substitutions a type parameter accepts:
//!   ... `where T: class` | Non-nullable reference types only — classes (including
//!   `Array<T>`, `OwningArray<T>`, and other heap collection types), interfaces,
//!   `string`, `Type`, function types. ... A record is a value type.
//! cites: 14.2, 9, 9.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 11068
//! notes: Harvested from the #11371 review's built-in-record family. The
//!   standard library declares `ExceptionInfo` as a `record`, and a record is a
//!   value type, so it is in none of the categories the `class` row admits; the
//!   substitution does not satisfy the constraint. The compiler admits it
//!   (recorded divergence, issue 11068).
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
public class Box<T> where T: class
end Box;
public class Program
  public static method Main(): int
    var b := new Box<ExceptionInfo>();
    return 0;
  end Main;
end Program;
