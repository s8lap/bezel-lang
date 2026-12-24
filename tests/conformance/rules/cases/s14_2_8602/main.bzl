//! case: s14_2_8602
//! doc: spec
//! section: 14.2
//! title: an inherited implementation whose restated set differs from the interface method's does not match it
//! rule: A method that a class inherits from a base class and that satisfies an
//!   interface method of the class inherits nothing from the interface: it
//!   matches (§11.2) only when its constraint set is equivalent to the
//!   interface method's.
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: equivalent
//! notes: rvm-8737 review, probes/x07c_local_iface_imported_base_differs. The
//!   imported base declares `where S: IBox<Other>`; the local interface's
//!   `where S: IBox<T>` is read at IQ<Num> as `where S: IBox<Num>`, a
//!   different set, so the inherited implementation matches no interface
//!   member and the class does not conform.
module Conf;
import Lib;
interface IQ<T>
  method Z<S>(a: S): int where S: IBox<T>;
end IQ;
class D: Base<Num>, IQ<Num>
  public constructor()
  end constructor;
end D;
class P
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end P;
