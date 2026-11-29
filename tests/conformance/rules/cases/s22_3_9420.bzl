//! case: s22_3_9420
//! doc: spec
//! section: 22.3
//! title: a lambda that passes `out` to a captured owned local that was assigned a fresh object is rejected
//! rule: no location of **owned state** — an owned local or `owned` parameter, an `owned` field, an
//!   owning-collection or owning-inline-array slot
//! cites: 28.3, 27.5
//! expect: reject
//! diagnostic: owned
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe r01_issue). b is a plain local
//!   assigned `new Pt(5)`, hence owned when the lambda captures it. Section 22.3 bars an owned
//!   local as a ref/out argument. The base admitted the lambda form because the captured binding
//!   was not read as owned state; the verdict is the same inside a lambda (28.3 Captured owned
//!   bindings also makes assignment to a captured owned binding a compile error). The accepting
//!   twin is s28_3_9404 (an `out var` declared inside the lambda). Green on staging (fix #9877).
module Conf;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    b := new Pt(5);
    var f := lambda() => d.TryGetValue("k", out b);
    var ok := f();
    return 0;
  end Main;
end Program;
