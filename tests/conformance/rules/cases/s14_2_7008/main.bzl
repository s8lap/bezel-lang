//! case: s14_2_7008
//! doc: spec
//! section: 14.2
//! title: the BARE spelling of the same reference with a non-conforming type argument is refused
//! rule: The `where` clause restricts the substitutions a type parameter accepts
//!   ... `where T: class` | Non-nullable reference types only — classes (including
//!   `Array<T>`, `OwningArray<T>`, and other heap collection types), interfaces,
//!   `string`, `Type`, function types.
//! cites: 14.2, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 11440
//! notes: The CONTROL of s14_2_7007: the bare spelling of the same
//!   declaration with the same non-conforming type argument is refused too, so
//!   the qualified spelling asks the same check.
module Conf;
import Lib;
public class Program
  public static method Main(): int
    var b := new Box<int>();
    Console.WriteLine(b.N);
    return 0;
  end Main;
end Program;
