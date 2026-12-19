//! case: s30_3_9601
//! doc: spec
//! section: 30.3
//! title: a faulted generic async task at T = string re-raises at Result and leaves the other tasks
//!   intact
//! rule: Reading `Result` on a completed task is always legal and non-blocking: on a faulted task it
//!   re-raises the exception; on a cancelled task it raises `OperationCanceledException`.
//! cites: 30.1, 30.3, 31
//! expect: run
//! output: 7160
//! issue: 10810
//! notes: Harvested from the #10810 review (rev-10810, probe r07). A generic async method or
//!   TaskCompletionSource at T = string must carry a string result exactly as the non-generic
//!   Task<string> does. Hand trace: GF fails when i mod 3 = 0 (67 values in 0..199), and Step then
//!   catches the re-raised InvalidOperationException and contributes 100, giving 6700; every other i
//!   contributes digits(i) + 1, which sums to 460; total 7160.
module Conf;

public class Program
  public static method Mk(i: int): string => i.ToString() + "x";
  public static method Use(x: string): int => x.Length;
  public static async method GF<T>(x: T, fail: bool): Task<T>
    await Task.Delay(0);
    if fail then throw new InvalidOperationException("f"); end if;
    return x;
  end GF;
  public static method Step(i: int): int
    var t := GF(Mk(i), i mod 3 = 0);
    var n := 0;
    try
      n := Use(t.Result);
    catch
      InvalidOperationException => do n := 100; end,
    end try;
    return n;
  end Step;

  public static method Main()
    var tot := 0;
    for var i in 0 ..< 200 do tot := tot + Step(i); end for;
    Console.WriteLine(tot);
  end Main;
end Program;
