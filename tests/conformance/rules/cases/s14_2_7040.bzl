//! case: s14_2_7040
//! doc: spec
//! section: 14.2
//! title: a nullable value type does not satisfy a `where T: value` constraint
//! rule: The `where` clause restricts the substitutions a type parameter accepts:
//!   ... `where T: value` | Non-nullable value types — records, enums, choices (§35),
//!   primitives, inline arrays (all forms), the unit type. A nullable value type
//!   (e.g. `int?`) does not satisfy `value`.
//! cites: 14.2, 7.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Harvested from the #11440 review's constraint family (§14.2). The type
//!   argument `int?` is a nullable value type, and the `value` row admits only
//!   non-nullable value types, so the substitution does not satisfy the
//!   constraint. The accepting twin s14_2_7047 uses the same declaration with a
//!   non-nullable type argument.
module Conf;
import System;
public class Box<T> where T: value
  public N: int := 1;
end Box;
public class Program
  public static method Main(): int
    var b: Box<int?>? := null;
    return 0;
  end Main;
end Program;
