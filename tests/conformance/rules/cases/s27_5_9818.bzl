//! case: s27_5_9818
//! doc: spec
//! section: 27.5
//! title: a constructor closure over a re-assigned parameter reads the final value (no
//!   constructor loop)
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice
//!   versa.
//! cites: 27.5, 27.3
//! expect: run
//! stdout: 3948 3948
//! notes: Harvested from the #9659 review (r43-rev-c168-9659, probe
//!   r11_noctorloop_nested_caller). A constructor parameter is ONE variable per activation
//!   (27.5): a closure formed before a later write still reads the final value. Base-green
//!   control for the loop shapes above (identical on base and tip). Trace: F = (len(base)
//!   + 3) + (len(base) + 3) because `s` ends as base + "xyy"; summed one construction
//!   late: 3948.
module Conf;
import System;
public class G<T>
  public F: () -> int;
  public constructor(s: string, t: T)
    s := s + "x";
    var g := lambda() => s.Length;
    s := s + "yy";
    this.F := lambda() => g() + s.Length;
  end constructor;
end G;
public class C
  public F: () -> int;
  public constructor(s: string)
    s := s + "x";
    var g := lambda() => s.Length;
    s := s + "yy";
    this.F := lambda() => g() + s.Length;
  end constructor;
end C;
public class Program
  public static method Main(): int
    var a := 0; var b := 0;
    var pa: () -> int := lambda() => 0;
    var pb: () -> int := lambda() => 0;
    for var j in 0 ..< 100 do
      for var z in 0 ..< 2 do
        var g := new G<int>("zz" + (j * 1000 + z).ToString(), j);
        a := a + pa(); pa := g.F;
        var c := new C("zz" + (j * 1000 + z).ToString());
        b := b + pb(); pb := c.F;
      end for;
    end for;
    Console.WriteLine($"{a + pa()} {b + pb()}");
    return 0;
  end Main;
end Program;
