//! case: s14_2_8603
//! doc: spec
//! section: 14.2
//! title: an implementation of an imported interface restates its set under the substitution
//! rule: the clauses may instead be restated in an equivalent form — the same
//!   constraint set per type parameter, compared order-insensitively and after
//!   type-alias resolution
//! cites: 14.2, 11.2, 2.8.2
//! expect: run
//! output: 5
//! notes: rvm-8737 review, probes/x01_imported_iface_same_set. The interface
//!   method's set is read under the implemented interface's substitution: the
//!   imported `IQ<T>`'s `where S: IBox<T>` is read at `IQ<Num>` as
//!   `where S: IBox<Num>`, which is the set the implementation restates.
module Conf;
import Dep;
class D: IQ<Num>
  public constructor()
  end constructor;
  public method Z<S>(a: S): int where S: IBox<Num> => a.Tag();
end D;
class P
  public static method Main(): int

    var d := new D();
    Console.WriteLine(d.Z(new Num()));
    return 0;
  end Main;
end P;
