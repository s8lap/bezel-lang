//! case: s27_5_9104
//! doc: spec
//! section: 27.5
//! title: a string? local declared in a loop body and captured every pass is a fresh variable, released once
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 2070
//! notes: Harvested from the #9878 review (r43-rev-c290-9878, probe v08). Trace: each of the three passes of
//!   the inner loop binds a fresh s, the lambda assigns it, the frame overwrites it with "x"+i, and 1+d is
//!   added; 3*(1+d) per i, sum = 3*690 = 2070. Base aborts with a refcount over-release.
module Conf;

public class Program
  public static method Run(i: int): int
    var n := 0;
    var k := 0;
    while k < 3 do
      var t := "abc" + k.ToString();
      var s: string? := "w" + k.ToString();
      var f := lambda() => do s := t; end;
      f();
      s := "x" + i.ToString();
      n := n + s!.Length;
      k := k + 1;
    end;
    return n;
  end Run;
  public static method Main()
    var sum := 0;
    var i := 0;
    while i < 200 do
      sum := sum + Program.Run(i);
      i := i + 1;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
