//! case: s22_3_9674
//! doc: spec
//! section: 22.3
//! title: a ref callee that assigns one ref parameter from another replaces the caller's lambda
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 1000 200500
//! issue: 9746
//! notes: Harvested from the #9746 review (r43-rev-c204ff-9746, probe t14_ref_second_param_write). On r30-c1
//!   before the #9746 fixes the frame freed the capture cell the caller still read after the call (a use-
//!   after-free the corpus runner cannot see); the printed numbers are the spec's. X(ref other, ref w)
//!   assigns f := g, so the caller's w becomes the lambda that returns 5. Every pass returns 5 from Use:
//!   total 1000. Acc is n + 1001 per pass: 200500. Pins the observable half only; the leak bound is
//!   residue.
module Conf;
public class Program
  public static Acc: int := 0;
  public static method X(ref g: () -> int, ref f: () -> int): int
    f := g;
    return 0;
  end X;
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var other := lambda() => 5;
    var a := Program.X(ref other, ref w);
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
