//! case: s7_2_7455
//! doc: spec
//! section: 7.2
//! title: an imported generic's T? fields hold and report a value at long
//! rule: A value type wrapped in `?` is an optional: it either holds a value or `null`.
//! cites: 2.8.3, 7.4, 14.1
//! expect: run
//! output: 37
//!   37
//!   True
//!   True
//!   True
//!   True
//!   21
//!   9
//!   False
//!   True
//!   True
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (p_long)
module A; import L;
public class M
  public static method Main(): int
    var v: long := 123456789012;
    using var g := new G<long>(v);
    var d: IV := g;
    Console.WriteLine(d.Sum());
    Console.WriteLine(g.Sum());
    Console.WriteLine(g.HasA());
    Console.WriteLine(g.HasC());
    Console.WriteLine(g.a! = v);
    Console.WriteLine(g.GetA()! = v);
    Console.WriteLine(g.post);
    Console.WriteLine(g.mid);
    g.SetC(null);
    Console.WriteLine(g.HasC());
    g.SetC(v);
    Console.WriteLine(g.HasC());
    Console.WriteLine(g.c! = v);
    return 0;
  end Main;
end M;
