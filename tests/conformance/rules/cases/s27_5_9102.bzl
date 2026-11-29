//! case: s27_5_9102
//! doc: spec
//! section: 27.5
//! title: a string? local captured on one branch only is released once on every path
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 690
//! notes: Harvested from the #9878 review (r43-rev-c290-9878, probe v05). Trace: s starts "w"+i; on even i
//!   the lambda is formed and called (s := t), on every i the frame then writes s := "x"+i and returns its
//!   length 1+d; sum over i of (1+d) = 200 + 490 = 690. Base aborts with a refcount over-release.
module Conf;

public class Program
  public static method Run(i: int): int
    var t := "abc" + i.ToString();
    var s: string? := "w" + i.ToString();
    if (i mod 2) = 0 then
      var f := lambda() => do s := t; end;
      f();
    end if;
    s := "x" + i.ToString();
    return s!.Length;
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
