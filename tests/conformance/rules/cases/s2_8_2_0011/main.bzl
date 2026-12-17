//! case: s2_8_2_0011
//! doc: spec
//! section: 2.8.2
//! title: an imported generic class whose indexer element is not its type
//!   parameter reads at an instantiation
//! rule: An external instantiation behaves identically to a same-module
//!   instantiation of the same generic at the same arguments. ...
//!   Cross-module use of a public generic is not restricted relative to
//!   same-module use.
//! cites: 2.8.2
//! expect: run
//! stdout: 7
//! notes: Harvested from r47-m15-xmod-generic-refusal
//!   (idx_non_generic_element), the admitting twin of the #10603 refusal.
//!   Multi-module: lib.bzl is module LXc (compiled -c), main.bzl imports
//!   it.
module XAc;
import LXc;

public class AppCc
  public static method Main(): int
    using var b := new GCc<string>();
    var r := b[1];
    Console.WriteLine(r);
    return 0;
  end Main;
end AppCc;
