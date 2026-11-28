//! case: s22_3_9670
//! doc: spec
//! section: 22.3
//! title: a ref callee that writes through a nested ref call replaces the caller's lambda
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 1800 200500
//! issue: 9746
//! notes: Harvested from the #9746 review (r43-rev-c204ff-9746, probe t01_nested_write). On r30-c1 before the
//!   #9746 fixes the frame freed the capture cell the caller still read after the call (a use-after-free
//!   the corpus runner cannot see); the printed numbers are the spec's. X forwards ref f to Y, which
//!   stores a lambda returning 9 into the caller's w (22.3: the argument is a true alias). Use returns w,
//!   so every pass calls it and gets 9: total 200 * 9 = 1800. After the call Use adds r() + 1000 = n +
//!   1001 to Acc: 50 * (1 + 2 + 3 + 4) + 200 * 1000 = 200500. Pins the observable half only; the leak
//!   bound is residue.
module Conf;
public class Program
  public static Acc: int := 0;
  public static method Y(ref f: () -> int)
    f := lambda() => 9;
  end Y;
  public static method X(ref f: () -> int): int
    Program.Y(ref f);
    return 1;
  end X;
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var a := Program.X(ref w);
    Program.Acc := Program.Acc + r() + 1000;
    return w;
  end Use;
  public static method Main(): int
    var total := 0;
    for var j in 0 ..< 200 do
      var f := Use(j mod 4);
      total := total + f();
    end for;
    Console.WriteLine($"{total} {Program.Acc}");
    return 0;
  end Main;
end Program;
