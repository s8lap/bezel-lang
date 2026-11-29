//! case: s27_5_9103
//! doc: spec
//! section: 27.5
//! title: a generic method run at two instantiations with a lambda-assigned string? local agrees at both
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1380
//! notes: Harvested from the #9878 review (r43-rev-c290-9878, probe v07). Trace: each Go<T> call returns the
//!   length of "x"+i, i.e. 1+d, and Run calls it at int and at string, so 2*(1+d) per i; sum = 2*690 = 1380.
//!   Base aborts with a refcount over-release.
module Conf;

public class Program
  public static method Go<T>(x: T, i: int): int
    var t := "abc" + i.ToString();
    var s: string? := null;
    var f := lambda() => do s := t; end;
    f();
    s := "x" + i.ToString();
    return s!.Length;
  end Go;

  public static method Run(i: int): int
    return Program.Go<int>(1, i) + Program.Go<string>("a", i);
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
