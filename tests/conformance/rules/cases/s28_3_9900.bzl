//! case: s28_3_9900
//! doc: spec
//! section: 28.3
//! title: a lambda argument in an if condition builds its own temporary and the condition still evaluates
//! rule: Conditions and guards are per-evaluation boundaries: temporaries never accumulate across iterations.
//! cites: 28.3, 27.3
//! expect: run
//! stdout: 1
//! notes: Harvested from the #9530 review (r43-rev-c119-9530-ff2, lam_min). An intermediate of the #9530 series
//!   discharged the lambda body's temporary into the enclosing condition's frame and the module failed to
//!   compile. The lambda body is its own function: `Shape.Named("p1000").Size()` is the string's length,
//!   5, so Apply returns 5, `5 > 0` holds and `t` becomes 1.
module Conf;

public choice Shape Circle(r: int), Named(n: string);
  public method Size(): int => (case this of Named(n) => n.Length, Circle(r) => r);
end Shape;

public class Program
  public static method Apply(f: (int) -> int, k: int): int => f(k);

  public static method Main()
    var t := 0;
    if Program.Apply(lambda(k: int) => Shape.Named("p" + k.ToString()).Size(), 1000) > 0 then t := 1; end;
    Console.WriteLine(t);
  end Main;
end Program;
