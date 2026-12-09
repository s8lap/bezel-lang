//! case: s7_2_7458
//! doc: spec
//! section: 7.2
//! title: an exporter-built imported generic at long and at a record reads its T? field
//! rule: A value type wrapped in `?` is an optional: it either holds a value or `null`.
//! cites: 2.8.3, 7.4, 14.1
//! expect: run
//! output: 123456789012
//!   21
//!   37
//!   7
//!   21
//!   37
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (x_facb)
module A; import L;
public class M
  public static method Main(): int
    using var gl := Fac2.MakeLong();
    Console.WriteLine(gl.a!);
    Console.WriteLine(gl.post);
    var dl: IV := gl;
    Console.WriteLine(dl.Sum());
    using var gr := Fac2.MakeRec();
    Console.WriteLine(gr.a!.X + gr.a!.Y);
    Console.WriteLine(gr.post);
    var dr: IV := gr;
    Console.WriteLine(dr.Sum());
    return 0;
  end Main;
end M;
