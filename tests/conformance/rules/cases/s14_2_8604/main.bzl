//! case: s14_2_8604
//! doc: spec
//! section: 14.2
//! title: an override of an imported intermediate override inherits the overridden member's own set
//! rule: An `override` of a generic method, and a method implementing a
//!   generic interface method … inherits the overridden or implemented
//!   declaration's constraints.
//! cites: 14.2, 12.1, 2.8.2
//! expect: run
//! output: 4040
//! notes: rvm-8737 review, probes/x08_imported_override_in_middle. `Base`
//!   declares two `S<T>` overloads; the one the override matches,
//!   `S<T>(a: Array<T>): int`, carries no clause, so the override inherits
//!   no constraint and the call with an `Array<int>` is admitted. The other
//!   overload's `where T: INumber<T>` is not the matched member's set.
module Conf;
import Mid;
import Lib;
extension Object
  public method Sum(): int => 4040;
end;
class D: C
  public constructor()
  end constructor;
  public override method S<T>(a: Array<T>): int => a.Sum();
end D;
class P
  public static method Main(): int
    var a := new Array<int>();
    var d := new D();
    Console.WriteLine(d.S(a));
    return 0;
  end Main;
end P;
