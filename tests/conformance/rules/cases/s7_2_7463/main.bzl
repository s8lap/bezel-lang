//! case: s7_2_7463
//! doc: spec
//! section: 7.2
//! title: an imported generic's T? field is set and tested at int, double and a class type
//! rule: A value type wrapped in `?` is an optional: it either holds a value or `null`.
//! cites: 2.8.3, 7.4
//! expect: run
//! output: True
//!   3
//!   21
//!   False
//!   1.5
//!   21
//!   False
//!   21
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (s_gm)
module A; import L;
public class M
  public static method Main(): int
    using var w := new W<int>();
    w.Set(3);
    Console.WriteLine(w.Has());
    Console.WriteLine(w.v!);
    var ig: IGet := w;
    Console.WriteLine(ig.Get());
    using var wd := new W<double>();
    Console.WriteLine(wd.Has());
    wd.Set(1.5);
    Console.WriteLine(wd.v!);
    var ig2: IGet := wd;
    Console.WriteLine(ig2.Get());
    using var wt := new W<Thing>();
    Console.WriteLine(wt.Has());
    var ig3: IGet := wt;
    Console.WriteLine(ig3.Get());
    return 0;
  end Main;
end M;
