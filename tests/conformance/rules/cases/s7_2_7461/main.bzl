//! case: s7_2_7461
//! doc: spec
//! section: 7.2
//! title: nullable user, record, enum and builtin fields of an imported class keep their layout
//! rule: A value type wrapped in `?` is an optional: it either holds a value or `null`.
//! cites: 2.8.3, 7.4
//! expect: run
//! output: 5
//!   5
//!   7
//!   4
//!   True
//!   8
//!   x
//!   21
//!   True
//!   5
//!   5
//!   11
//!   6
//!   True
//!   77
//!   21
//!   True
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (r_nonnull)
module A; import L;
public class M
  public static method Main(): int
    using var h := new Holder();
    h.t := new Thing();
    h.p := new Pt(3, 4);
    h.c := Color.Green;
    h.i := 8;
    h.s := "x";
    Console.WriteLine(h.t!.id);
    Console.WriteLine(h.GetT()!.id);
    Console.WriteLine(h.p!.X + h.p!.Y);
    Console.WriteLine(h.GetP()!.Y);
    Console.WriteLine(h.c! = Color.Green);
    Console.WriteLine(h.i!);
    Console.WriteLine(h.s!);
    Console.WriteLine(h.post);
    h.SetT(null);
    Console.WriteLine(h.GetT() = null);
    using var g := new GH<int>();
    g.t := new Thing();
    g.p := new Pt(5, 6);
    g.c := Color.Green;
    g.v := 77;
    Console.WriteLine(g.t!.id);
    Console.WriteLine(g.GetT()!.id);
    Console.WriteLine(g.p!.X + g.p!.Y);
    Console.WriteLine(g.GetP()!.Y);
    Console.WriteLine(g.c! = Color.Green);
    Console.WriteLine(g.v!);
    Console.WriteLine(g.post);
    g.SetT(null);
    Console.WriteLine(g.GetT() = null);
    return 0;
  end Main;
end M;
