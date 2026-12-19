//! case: s30_1_9605
//! doc: spec
//! section: 30.1
//! title: a two-parameter generic async method returning its second type argument at string completes
//!   with it
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 30.1, 14.1
//! expect: run
//! output: 1380
//! issue: 10810
//! notes: Harvested from the #10810 review (rev-10810, probe r17). A generic async method or
//!   TaskCompletionSource at T = string must carry a string result exactly as the non-generic
//!   Task<string> does. Hand trace: Mk(i) is i.ToString() + "x", so Use(Mk(i)) = digits(i) + 1, which
//!   sums to 690 over 0..199 (10 one-digit, 90 two-digit, 100 three-digit values). G2<T, U> is
//!   instantiated at (int, string) and returns y: U = string; the result read twice gives total 1380.
module Conf;

public class Program
  public static method Mk(i: int): string => i.ToString() + "x";
  public static method Use(x: string): int => x.Length;
  public static async method G2<T, U>(x: T, y: U): Task<U>
    await Task.Delay(0);
    return y;
  end G2;
  public static method Step(i: int): int
    var t := G2(i, Mk(i));
    return Use(t.Result) + Use(t.Result);
  end Step;

  public static method Main()
    var tot := 0;
    for var i in 0 ..< 200 do tot := tot + Step(i); end for;
    Console.WriteLine(tot);
  end Main;
end Program;
