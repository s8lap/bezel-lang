//! case: s22_3_9671
//! doc: spec
//! section: 22.3
//! title: a ref callee that writes on one branch only leaves the caller's lambda on the other
//! rule: `ref` — pass by reference. The caller writes `ref` at the call site.
//! cites: 22.3, 27.5, 28.9
//! expect: run
//! stdout: 1150 200500
//! issue: 9746
//! notes: Harvested from the #9746 review (r43-rev-c204ff-9746, probe t02_one_branch). On r30-c1 before the
//!   #9746 fixes the frame freed the capture cell the caller still read after the call (a use-after-free
//!   the corpus runner cannot see); the printed numbers are the spec's. X(ref w, n) stores a lambda
//!   returning 9 into w only when n > 1. So n = 0 and 1 keep w = r() + 1 (2 and 3), n = 2 and 3 get 9.
//!   Per four passes 2 + 3 + 9 + 9 = 23; times 50 = 1150. Acc is n + 1001 per pass: 200500. Pins the
//!   observable half only; the leak bound is residue.
module Conf;
public class Program
  public static Acc: int := 0;
  public static method X(ref f: () -> int, c: int): int
    if c > 1 then
      f := lambda() => 9;
    end if;
    return f();
  end X;
  public static method Use(n: int): () -> int
    var r := lambda() => n + 1;
    var w := lambda() => r() + 1;
    var a := Program.X(ref w, n);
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
