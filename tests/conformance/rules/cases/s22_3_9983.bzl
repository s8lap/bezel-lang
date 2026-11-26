//! case: s22_3_9983
//! doc: spec
//! section: 22.3
//! title: a for range bound that is a conditional over a field copies the field into the ref location
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9249 review (r43-rev-c98-9249, probe v1_cond_bound). Admitting control for the
//!   narrow fix: the bound `if src.N > 1 then src.N else 1` is 2 (b.N), the loop runs twice and each `x
//!   := src.F` stores b's function value into the aliased `a.F` (22.3: callee writes are visible through
//!   the caller's location), so `a.F()` and `b.F()` are both 2: 4 per pass, 200 x 4 = 800. The pre-fix
//!   compiler aborted (over-release) on this call-free shape.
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
    for var k in 0 ..< (if src.N > 1 then src.N else 1) do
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
