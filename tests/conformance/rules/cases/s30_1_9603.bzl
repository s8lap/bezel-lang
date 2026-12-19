//! case: s30_1_9603
//! doc: spec
//! section: 30.1
//! title: a synchronous generic method forwarding a generic async task at T = string keeps its result
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 30.1, 14.1
//! expect: run
//! output: 1380
//! issue: 10810
//! notes: Harvested from the #10810 review (rev-10810, probe r20). A generic async method or
//!   TaskCompletionSource at T = string must carry a string result exactly as the non-generic
//!   Task<string> does. Hand trace: Mk(i) is i.ToString() + "x", so Use(Mk(i)) = digits(i) + 1, which
//!   sums to 690 over 0..199 (10 one-digit, 90 two-digit, 100 three-digit values). Fwd<U> returns G(u)
//!   unawaited; reading the result twice gives 2 * (digits + 1) per i: total 1380.
module Conf;

public class Program
  public static method Mk(i: int): string => i.ToString() + "x";
  public static method Use(x: string): int => x.Length;
  public static async method G<T>(x: T): Task<T>
    await Task.Delay(0);
    return x;
  end G;
  public static method Fwd<U>(u: U): Task<U>
    return G(u);
  end Fwd;
  public static method Step(i: int): int
    var t := Fwd(Mk(i));
    return Use(t.Result) + Use(t.Result);
  end Step;

  public static method Main()
    var tot := 0;
    for var i in 0 ..< 200 do tot := tot + Step(i); end for;
    Console.WriteLine(tot);
  end Main;
end Program;
