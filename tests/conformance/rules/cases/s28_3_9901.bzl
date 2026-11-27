//! case: s28_3_9901
//! doc: spec
//! section: 28.3
//! title: a generic body first instantiated from an if condition keeps its own temporary inside its own body
//! rule: Conditions and guards are per-evaluation boundaries: temporaries never accumulate across iterations.
//! cites: 28.3, 14.1
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9530 review (r43-rev-c119-9530-ff2, gen_min). The instantiation of `G<int>` is
//!   requested while the caller's `if` condition is being lowered; an intermediate of the series armed the
//!   caller's condition boundary inside the generic body and the module failed to compile. Trace:
//!   `Shape.Named("g1").Size()` is the length of "g1", 2; `G<int>(0) > 0`; `t` becomes 1.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  public static method G<T>(x: T): int
    var n := Shape.Named("g" + (1).ToString()).Size();
    return n;
  end G;

  public static method Main()
    var i := 0;
    var t := 0;
    if Program.G<int>(i) > 0 then t := 1; end;
    Console.WriteLine(t);
  end Main;
end Program;
