//! case: s30_1_9602
//! doc: spec
//! section: 30.1
//! title: a generic async method awaited from a generic async method at T = string completes with its
//!   argument
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 30.1, 30.2, 14.1
//! expect: run
//! output: 1380
//! issue: 10810
//! notes: Harvested from the #10810 review (rev-10810, probe r09). A generic async method or
//!   TaskCompletionSource at T = string must carry a string result exactly as the non-generic
//!   Task<string> does. Hand trace: Mk(i) is i.ToString() + "x", so Use(Mk(i)) = digits(i) + 1, which
//!   sums to 690 over 0..199 (10 one-digit, 90 two-digit, 100 three-digit values). H<U> awaits G<U> and
//!   returns the value; Step reads the result twice, so each i contributes 2 * (digits + 1): total
//!   1380.
module Conf;

public class Program
  public static method Mk(i: int): string => i.ToString() + "x";
  public static method Use(x: string): int => x.Length;
  public static async method G<T>(x: T): Task<T>
    await Task.Delay(0);
    return x;
  end G;
  public static async method H<U>(u: U): Task<U>
    var v := await G(u);
    return v;
  end H;
  public static method Step(i: int): int
    var t := H(Mk(i));
    return Use(t.Result) + Use(t.Result);
  end Step;

  public static method Main()
    var tot := 0;
    for var i in 0 ..< 200 do tot := tot + Step(i); end for;
    Console.WriteLine(tot);
  end Main;
end Program;
