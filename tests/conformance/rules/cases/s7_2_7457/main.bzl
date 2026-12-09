//! case: s7_2_7457
//! doc: spec
//! section: 7.2
//! title: an imported generic instantiated by the exporter keeps its T? fields readable by the importer
//! rule: A value type wrapped in `?` is an optional: it either holds a value or `null`.
//! cites: 2.8.3, 7.4, 14.1
//! expect: run
//! output: 37
//!   37
//!   11
//!   11
//!   21
//!   9
//!   False
//!   99
//!   1.5
//!   21
//!   37
//!   True
//!   21
//!   hi
//!   21
//!   37
//!   28
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (q_fac)
module A; import L;
public class M
  public static method Main(): int
    using var gi := Fac.MakeInt();
    var di: IV := gi;
    Console.WriteLine(di.Sum());
    Console.WriteLine(gi.Sum());
    Console.WriteLine(gi.a!);
    Console.WriteLine(gi.GetA()!);
    Console.WriteLine(gi.post);
    Console.WriteLine(gi.mid);
    gi.SetC(null);
    Console.WriteLine(gi.HasC());
    gi.SetC(99);
    Console.WriteLine(gi.c!);
    using var gd := Fac.MakeDouble();
    Console.WriteLine(gd.a!);
    Console.WriteLine(gd.post);
    Console.WriteLine(gd.Sum());
    using var gb := Fac.MakeBool();
    Console.WriteLine(gb.a!);
    Console.WriteLine(gb.post);
    using var gs := Fac.MakeStr();
    Console.WriteLine(gs.a!);
    Console.WriteLine(gs.post);
    var ds: IV := gs;
    Console.WriteLine(ds.Sum());
    // importer instantiates too, same types
    using var gi2 := new G<int>(7);
    Console.WriteLine(gi2.a! + gi2.post);
    return 0;
  end Main;
end M;
