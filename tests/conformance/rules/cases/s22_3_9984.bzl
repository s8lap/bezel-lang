//! case: s22_3_9984
//! doc: spec
//! section: 22.3
//! title: a for range bound over a field copies the field into the ref location on every iteration
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9249 review (r43-rev-c98-9249, probe c2_for_range_field_bound). Admitting
//!   control for the narrow fix: the bound `src.N + 1` is 3, the loop stores b's function value into the
//!   aliased `a.F` three times (22.3), so both calls return 2: 4 per pass, 200 x 4 = 800. The pre-fix
//!   compiler aborted (over-release) here.
module Conf;

public class Hold
  public F: () -> int;
  public N: int;

  public constructor(n: int)
    F := lambda() => n;
    N := n;
  end constructor;
end Hold;

public class Program
  public static method Many(ref x: () -> int, src: Hold)
    for var k in 0 ..< src.N + 1 do
      x := src.F;
    end for;
  end Many;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1);
      var b := new Hold(2);
      Program.Many(ref a.F, b);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
