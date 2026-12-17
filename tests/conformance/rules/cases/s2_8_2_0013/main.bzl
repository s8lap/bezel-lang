//! case: s2_8_2_0013
//! doc: spec
//! section: 2.8.2
//! title: an imported generic interface with its imported implementing
//!   class: indexer read via the interface
//! rule: An external instantiation behaves identically to a same-module
//!   instantiation of the same generic at the same arguments. ...
//!   Cross-module use of a public generic is not restricted relative to
//!   same-module use.
//! cites: 2.8.2, 11.2
//! expect: run
//! stdout: abc
//! notes: Harvested from r47-m15-xmod-generic-refusal
//!   (idx_iface_imported_nongeneric_impl), admitting twin of the #10603
//!   refusal. Multi-module: lib.bzl holds IK<T> and CK, main.bzl imports
//!   it.
module AI2;
import LI2;

public class CJ2
  public static method Main(): int
    using var c := new CK();
    var r: IK<string> := c;
    var v := r[1];
    Console.WriteLine(v);
    return 0;
  end Main;
end CJ2;
