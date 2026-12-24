//! case: s14_2_8605
//! doc: spec
//! section: 14.2
//! title: the inherited constraint of an imported base reaches the call through two module boundaries
//! rule: An `override` of a generic method, and a method implementing a
//!   generic interface method … inherits the overridden or implemented
//!   declaration's constraints. … An unsatisfied constraint is a compile
//!   error at that site, naming the constraint, the argument and the
//!   parameter it turns on
//! cites: 14.2, 12.1, 2.8.2
//! expect: reject
//! diagnostic: constraint
//! notes: rvm-8737 review, probes/x09_imported_chain_keeps_constraint — the
//!   must-still-refuse twin of s14_2_8604. `Base`'s only `S<T>` carries
//!   `where T: INumber<T>`; the override in the middle module inherits it, and
//!   so does the override in this one, so the call at `Array<int>` fails the
//!   constraint: `int` satisfies no `INumber<int>`.
module Conf;
import Mid;
import Lib;
class D: C
  public constructor()
  end constructor;
  public override method S<T>(a: Array<T>): int => 0;
end D;
class P
  public static method Main(): int
    var a := new Array<int>();
    var d := new D();
    Console.WriteLine(d.S(a));
    return 0;
  end Main;
end P;
