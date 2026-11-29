//! case: s27_5_9105
//! doc: spec
//! section: 27.5
//! title: a lambda passed as an argument that assigns a captured string? local leaves the later write sound
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 890
//! notes: Harvested from the #9878 review (r43-rev-c290-9878, probe v10). Trace: Call runs the lambda, which
//!   assigns s and returns 1; the frame then writes s := "x"+i and returns its length plus 1, 2+d per i; sum
//!   = 400 + 490 = 890. Base aborts with a refcount over-release.
module Conf;

public class Program
  public static method Call(g: () -> int): int => g();

  public static method Run(i: int): int
    var t := "abc" + i.ToString();
    var s: string? := null;
    var k := Program.Call(lambda(): int => do s := t; return 1; end);
    s := "x" + i.ToString();
    return s!.Length + k;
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
