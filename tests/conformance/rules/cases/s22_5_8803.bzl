//! case: s22_5_8803
//! doc: spec
//! section: 22.5
//! title: record-valued defaults at Object and record parameters of a generic
//!   class are admitted
//! rule: A default-value expression must be type-compatible with the
//!   parameter's declared type
//! cites: 22.5, 5.1
//! expect: run
//! stdout: 1
//! issue: 10453
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m24_admit_param_defaults_object_record).
module Conf;
// trace: A Point converts to Object by boxing (5.1) and to Point identically, so both defaults are type-compatible with their parameters. h.F() omits both, c = Point(1, 2), and F returns c.X = 1.

public record Point(X: int, Y: int);
public class H<T>
  public method F(a: Object := new Point(1, 2), c: Point := new Point(1, 2)): int
    return c.X;
  end F;
end H;
public class Program
  public static method Main()
    var h := new H<string>();
    Console.WriteLine(h.F().ToString());
  end Main;
end Program;
