//! case: s30_11_9601
//! doc: spec
//! section: 30.11
//! title: a generic TaskCompletionSource at T = string completes with SetResult or faults with
//!   SetException
//! rule: For non-class T (copyable value, string, runtime-managed), the produced `Task<T>` carries no
//!   ownership across the await boundary; the standard `TaskCompletionSource<T>` is sufficient.
//! cites: 30.3, 30.11, 14.1
//! expect: run
//! output: 7160
//! issue: 10810
//! notes: Harvested from the #10810 review (rev-10810, probe r08). A generic async method or
//!   TaskCompletionSource at T = string must carry a string result exactly as the non-generic
//!   Task<string> does. Hand trace: SetE<T> faults the source when i mod 3 = 0 (67 values; Step catches
//!   the re-raised exception at Result and contributes 100) and otherwise stores the string (digits(i)
//!   + 1, summing to 460 over the other 133 values); total 6700 + 460 = 7160.
module Conf;
import System.Threading;

public class Program
  public static method Mk(i: int): string => i.ToString() + "x";
  public static method Use(x: string): int => x.Length;
  public static method SetE<T>(tcs: TaskCompletionSource<T>, x: T, fail: bool)
    if fail then
      tcs.SetException(new InvalidOperationException("e"));
    else
      tcs.SetResult(x);
    end if;
  end SetE;
  public static method Step(i: int): int
    using var tcs := new TaskCompletionSource<string>();
    SetE(tcs, Mk(i), i mod 3 = 0);
    var n := 0;
    try
      n := Use(tcs.Task.Result);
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
