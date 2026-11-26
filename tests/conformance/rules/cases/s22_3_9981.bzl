//! case: s22_3_9981
//! doc: spec
//! section: 22.3
//! title: a loop condition interpolating a class whose ToString replaces the aliased ref field is honoured
//! rule: A `ref` argument naming a mutable local or writable field is a true alias: callee writes are visible through the caller's location immediately
//! cites: 22.3, 8.5, 28.9
//! expect: run
//! stdout: 15800
//! notes: Harvested from the #9249 review (r43-rev-c98-9249, probe t2_while_cond_interp_tostring). `Many`
//!   takes `ref x` aliased to `a.F`; the interpolation `$"{h}"` renders `h` through its `ToString`
//!   override (8.5), which replaces `h.F` (h is `a`) and returns the empty string, so `"" <> ""` is
//!   false. The loop body `x := src.F` therefore never runs, `a.F()` is the replaced 77 and `b.F()` is 2:
//!   79 per pass, 200 x 79 = 15800. A compiler that summarised the callee's loop as a store into the
//!   `ref` location and released the field's old function value around it would abort (over-release) or
//!   leak here. Narrow scope: this pins the refusal of user code in a loop control only, not
//!   virtual/cross-module callees or `ref` forwarding.
module Conf;

public class Hold
  public F: () -> int;

  public constructor(n: int)
    F := lambda() => n;
  end constructor;

  public override method ToString(): string
    F := lambda() => 77;
    return "";
  end ToString;
end Hold;

public class Program
  public static method Many(ref x: () -> int, src: Hold, h: Hold)
    while $"{h}" <> "" do
      x := src.F;
    end while;
  end Many;

  public static method Main(): int
    var sum := 0;
    for var i in 0 ..< 200 do
      var a := new Hold(1);
      var b := new Hold(2);
      Program.Many(ref a.F, b, a);
      sum := sum + a.F() + b.F();
    end for;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
