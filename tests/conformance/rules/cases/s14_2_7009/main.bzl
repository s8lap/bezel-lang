//! case: s14_2_7009
//! doc: spec
//! section: 14.2
//! title: a MODULE-QUALIFIED generic name with a conforming type argument is admitted
//! rule: The `where` clause restricts the substitutions a type parameter accepts
//!   ... `where T: class` | Non-nullable reference types only — classes (including
//!   `Array<T>`, `OwningArray<T>`, and other heap collection types), interfaces,
//!   `string`, `Type`, function types.
//!   No restrictions beyond visibility. Cross-module use of a public generic is
//!   not restricted relative to same-module use (§2.8.2).
//! cites: 14.2, 14.1, 2.7
//! expect: run
//! output: 1
//! notes: The accepting twin of s14_2_7007: the same qualified spelling with
//!   a type argument that satisfies the constraint is admitted, and the
//!   instantiation runs.
module Conf;
import Lib;
public class Program
  public static method Main(): int
    var b := new Lib.Box<Lib.C>();
    Console.WriteLine(b.N);
    return 0;
  end Main;
end Program;
