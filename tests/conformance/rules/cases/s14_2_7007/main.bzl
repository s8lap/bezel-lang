//! case: s14_2_7007
//! doc: spec
//! section: 14.2
//! title: a MODULE-QUALIFIED generic name with a non-conforming type argument is refused
//! rule: The `where` clause restricts the substitutions a type parameter accepts
//!   ... `where T: class` | Non-nullable reference types only — classes (including
//!   `Array<T>`, `OwningArray<T>`, and other heap collection types), interfaces,
//!   `string`, `Type`, function types.
//!   No restrictions beyond visibility. Cross-module use of a public generic is
//!   not restricted relative to same-module use (§2.8.2).
//! cites: 14.2, 14.1, 2.7
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 11440
//! notes: Harvested from the #11440 review's corpus-candidates
//!   (s14_2_11440_qualified_unconstrained_generic's refused twin). The
//!   qualified spelling names the same declaration as the bare one, so the
//!   `where T: class` check is asked of the type argument `int` at the
//!   instantiation site, and `int` is a value type and in none of the row's
//!   admitted categories.
module Conf;
import Lib;
public class Program
  public static method Main(): int
    var b := new Lib.Box<int>();
    Console.WriteLine(b.N);
    return 0;
  end Main;
end Program;
