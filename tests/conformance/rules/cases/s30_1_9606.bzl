//! case: s30_1_9606
//! doc: spec
//! section: 30.1
//! title: awaiting a generic async task at T = string and discarding its result completes normally
//! rule: a result of type T, with no transferable ownership obligation on the awaiter
//! cites: 30.1, 30.2
//! expect: run
//! output: 200
//! issue: 10810
//! notes: Harvested from the #10810 review (rev-10810, probe r19). A generic async method or
//!   TaskCompletionSource at T = string must carry a string result exactly as the non-generic
//!   Task<string> does. Hand trace: A awaits G(Mk(i)) as an expression statement (the result is
//!   dropped) and returns 1, so 200 calls sum to 200.
module Conf;

public class Program
  public static method Mk(i: int): string => i.ToString() + "x";
  public static method Use(x: string): int => x.Length;
  public static async method G<T>(x: T): Task<T>
    await Task.Delay(0);
    return x;
  end G;
  public static async method A(i: int): Task<int>
    await G(Mk(i));
    return 1;
  end A;
  public static method Step(i: int): int
    return A(i).Result;
  end Step;

  public static method Main()
    var tot := 0;
    for var i in 0 ..< 200 do tot := tot + Step(i); end for;
    Console.WriteLine(tot);
  end Main;
end Program;
