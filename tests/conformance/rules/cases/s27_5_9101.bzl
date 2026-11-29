//! case: s27_5_9101
//! doc: spec
//! section: 27.5
//! title: a lambda-assigned string? local read with ?? in the frame before and after keeps one shared value
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1780
//! notes: Harvested from the #9878 review (r43-rev-c290-9878, probe v04). Trace: Run(i) reads (s ??
//!   "").Length = 0 before f() (s is null), then after f() s = "abc"+i so the read is 3+d, then s := "x"+i
//!   adds 1+d, where d is the digit count of i (1 for 0..9, 2 for 10..99, 3 for 100..199); 4+2d per call, sum
//!   over 200 calls = 800 + 2*490 = 1780. Base aborts with a refcount over-release.
module Conf;

public class Program
  public static method Run(i: int): int
    var t := "abc" + i.ToString();
    var s: string? := null;
    var f := lambda() => do s := t; end;
    var a := (s ?? "").Length;
    f();
    var b := (s ?? "zz").Length;
    s := "x" + i.ToString();
    return a + b + (s ?? "").Length;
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
