//! case: s2_8_2_0012
//! doc: spec
//! section: 2.8.2
//! title: an imported generic interface's indexer is read through a local
//!   implementing class
//! rule: An external instantiation behaves identically to a same-module
//!   instantiation of the same generic at the same arguments. ...
//!   Cross-module use of a public generic is not restricted relative to
//!   same-module use.
//! cites: 2.8.2, 11.2
//! expect: run
//! stdout: abc
//! notes: Harvested from r47-m15-xmod-generic-refusal
//!   (idx_iface_local_impl), admitting twin of the #10603 refusal.
//!   Multi-module: lib.bzl is module LI1, main.bzl imports it.
module AI1;
import LI1;

public class CJ: IJ<string>
  private _v: string := "abc";

  public property [i: int]: string
    get => _v;
  end;
end CJ;

public class CJMain
  public static method Main(): int
    using var c := new CJ();
    var r: IJ<string> := c;
    var v := r[1];
    Console.WriteLine(v);
    return 0;
  end Main;
end CJMain;
