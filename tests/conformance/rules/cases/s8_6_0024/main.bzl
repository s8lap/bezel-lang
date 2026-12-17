//! case: s8_6_0024
//! doc: spec
//! section: 8.6
//! title: a record declared in an imported module is boxed at a local
//!   Object formal and renders its fields
//! rule: When a value type is used where `Object` (or an interface
//!   implemented by the value type) is expected, the value is **boxed**: a
//!   heap-allocated wrapper holds the value. ... The defaults above are
//!   generated for every type of the applicable kind, wherever declared
//! cites: 8.6, 8.5, 2.8.2
//! expect: run
//! stdout: Pt(X: 1, Y: 2)
//! notes: Harvested from rev-m39 (p_record_libtype_appcallee): the
//!   cross-module direction that works, the box is minted and dispatched in
//!   the importing module. Multi-module: lib.bzl declares the record.
module App;
import XL;

public class M
  public static method F(x: Object): string
    return x.ToString();
  end F;
end M;

public class Program
  public static method Main(): int
    var p := new Pt(1, 2);
    Console.WriteLine(M.F(p));
    return 0;
  end Main;
end Program;
