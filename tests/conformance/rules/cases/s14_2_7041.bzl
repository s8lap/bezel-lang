//! case: s14_2_7041
//! doc: spec
//! section: 14.2
//! title: a nullable type does not satisfy a `where T: notnull` constraint
//! rule: The `where` clause restricts the substitutions a type parameter accepts:
//!   ... `where T: notnull` | Non-nullable types only (value or reference). A nullable
//!   type, value or reference, is excluded.
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from the #11440 review's constraint family (§14.2). The type
//!   argument `string?` is a nullable type, and the `notnull` row admits only
//!   non-nullable types, so the substitution does not satisfy the constraint.
module Conf;
import System;
public class Box<T> where T: notnull
  public N: int := 1;
end Box;
public class Program
  public static method Main(): int
    var b: Box<string?>? := null;
    return 0;
  end Main;
end Program;
