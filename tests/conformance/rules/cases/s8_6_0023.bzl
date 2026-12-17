//! case: s8_6_0023
//! doc: spec
//! section: 8.6
//! title: a positional record passed where an Object formal is expected is
//!   boxed and renders its fields
//! rule: When a value type is used where `Object` (or an interface
//!   implemented by the value type) is expected, the value is **boxed**: a
//!   heap-allocated wrapper holds the value. ... For positional records: a
//!   representation of fields, e.g. `"Point(X: 10, Y: 20)"`.
//! cites: 8.6, 8.5, 9.1
//! expect: run
//! stdout: Pt(X: 1, Y: 2)
//! notes: Harvested from rev-m39 (p_record_local). Same-module twin of the
//!   cross-module shape the rejected #10661 touched.
module App;

public record Pt(X: int, Y: int);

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
