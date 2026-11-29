//! case: s27_5_9107
//! doc: spec
//! section: 27.5
//! title: lambdas in a constructor body and a getter body assigning a captured string? local are sound
//! rule: Modifications to a captured variable inside the lambda are visible outside, and vice versa.
//! cites: 27.5, 28.9
//! expect: run
//! stdout: 1090
//! notes: Harvested from the #9878 review (r43-rev-c290-9878, probe v23). Trace: the constructor leaves n =
//!   1+d(i), the getter writes and reads strings of the digits of n, a single digit for n in 2..4, so Len =
//!   2; sum of n = 690 and sum of Len = 400, total 1090. Base aborts with a refcount over-release.
module Conf;

public class Box
  public n: int;

  public constructor(i: int)
    var t := "abc" + i.ToString();
    var s: string? := null;
    var f := lambda() => do s := t; end;
    f();
    s := "x" + i.ToString();
    this.n := s!.Length;
  end constructor;

  public property Len: int
    get => do
      var s: string? := "w" + this.n.ToString();
      var f := lambda() => do s := "yy" + this.n.ToString(); end;
      f();
      s := "x" + this.n.ToString();
      return s!.Length;
    end;
  end Len;
end Box;

public class Program
  public static method Main()
    var sum := 0;
    var i := 0;
    while i < 200 do
      var b := new Box(i);
      sum := sum + b.n + b.Len;
      i := i + 1;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
