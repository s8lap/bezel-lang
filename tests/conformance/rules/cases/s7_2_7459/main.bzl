//! case: s7_2_7459
//! doc: spec
//! section: 7.2
//! title: a class subclassing an imported generic at int and at double reads the inherited T? field
//! rule: A value type wrapped in `?` is an optional: it either holds a value or `null`.
//! cites: 2.8.3, 7.4, 14.1
//! expect: run
//! output: 142
//!   37
//!   100
//!   21
//!   False
//!   237
//!   2.5
//!   200
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (z_sub)
module A; import L;
public class D: G<int>
  public extra: int := 100;
  public constructor() base(5); end constructor;
  public method Total(): int return Sum() + extra + a!; end Total;
end D;
public class D2: G<double>
  public extra: int := 200;
  public constructor() base(2.5); end constructor;
  public method Total(): int return Sum() + extra; end Total;
end D2;
public class M
  public static method Main(): int
    using var d := new D();
    Console.WriteLine(d.Total());
    var i: IV := d;
    Console.WriteLine(i.Sum());
    Console.WriteLine(d.extra);
    Console.WriteLine(d.post);
    d.SetC(null);
    Console.WriteLine(d.HasC());
    using var e := new D2();
    Console.WriteLine(e.Total());
    Console.WriteLine(e.a!);
    Console.WriteLine(e.extra);
    return 0;
  end Main;
end M;
