//! case: s7_1_7451
//! doc: spec
//! section: 7.1
//! title: nullable collection and interface fields of an imported generic stay readable beside a T? field
//! rule: A plain reference type is non-nullable; a `?` suffix produces its nullable form
//! cites: 2.8.3, 7.4
//! expect: run
//! output: 1
//!   0
//!   3
//!   True
//!   21
//!   True
//!   True
//!   9
//!   21
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (w_bi)
module A; import L;
public class M
  public static method Main(): int
    using var h := new Holder();
    Console.WriteLine(h.l!.Count);
    Console.WriteLine(h.d!.Count);
    Console.WriteLine(h.i!.Sum());
    Console.WriteLine(h.o = null);
    Console.WriteLine(h.post);
    using var g := new GH<int>();
    g.v := 9;
    Console.WriteLine(g.l = null);
    Console.WriteLine(g.i = null);
    Console.WriteLine(g.v!);
    Console.WriteLine(g.post);
    return 0;
  end Main;
end M;
