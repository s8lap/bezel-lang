//! case: s27_5_9106
//! doc: spec
//! section: 27.5
//! title: a copy of a lambda-assigned string? local keeps its value when the frame overwrites the original
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1780
//! notes: Harvested from the #9878 review (r43-rev-c290-9878, probe v18). Trace: f() makes s = "abc"+i, u :=
//!   s copies that string, s := "x"+i overwrites the original, so u keeps 3+d characters and s has 1+d; 4+2d
//!   per i, sum = 800 + 980 = 1780. Base aborts with a refcount over-release.
module Conf;

public class Program
  public static method Run(i: int): int
    var t := "abc" + i.ToString();
    var s: string? := null;
    var f := lambda() => do s := t; end;
    f();
    var u := s;
    s := "x" + i.ToString();
    return u!.Length + s!.Length;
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
