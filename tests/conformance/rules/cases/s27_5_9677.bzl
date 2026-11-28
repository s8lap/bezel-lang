//! case: s27_5_9677
//! doc: spec
//! section: 27.5
//! title: a ref callee that captures its ref formal and then writes it replaces the caller's lambda
//! rule: a `ref` parameter aliases the caller's location, so a write through the closure is a write to it
//! cites: 27.5, 22.3, 28.9
//! expect: run
//! stdout: 1800 200500
//! issue: 9746
//! notes: Harvested from the #9746 review (r43-rev-c204ff-9746, probe t07_captured_in_lambda_write). On r30-c1
//!   before the #9746 fixes the frame freed the capture cell the caller still read after the call (a use-
//!   after-free the corpus runner cannot see); the printed numbers are the spec's. X captures its ref
//!   formal f in g, then stores a lambda returning 9 through f (a ref parameter's capture names the
//!   caller's location) and returns g(). The caller's w is the lambda returning 9; every pass returns 9
//!   from Use: total 1800. Acc is n + 1001 per pass: 200500. Pins the observable half only; the leak
//!   bound is residue.
module Conf;
public class Program
  public static Acc: int := 0;
  public static method X(ref f: () -> int): int
    var g := lambda() => f();
    f := lambda() => 9;
    return g();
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
