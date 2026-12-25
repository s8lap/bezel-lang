//! case: s14_2_7047
//! doc: spec
//! section: 14.2
//! title: a non-nullable value type satisfies a `where T: value` constraint
//! rule: The `where` clause restricts the substitutions a type parameter accepts:
//!   ... `where T: value` | Non-nullable value types — records, enums, choices (§35),
//!   primitives, inline arrays (all forms), the unit type. A nullable value type
//!   (e.g. `int?`) does not satisfy `value`.
//! cites: 14.2, 7.1
//! expect: run
//! output: 1
//! notes: The accepting twin of s14_2_7040: the same declaration, with a
//!   non-nullable value type as the type argument. The instantiation runs and
//!   the member reads its value.
module Conf;
import System;
public class Box<T> where T: value
  public N: int := 1;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    Console.WriteLine(b.N);
    return 0;
  end Main;
end Program;
