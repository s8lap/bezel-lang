//! case: s30_3_9820
//! doc: spec
//! section: 30.3
//! title: a startup-thread Result read inside a finally block makes progress after a return in the try
//! rule: `Wait()` and `Result` are synchronous escape hatches for **code running outside any domain** — in practice, the synchronous portion of program startup: a non-`async` `Main`, and code it calls directly on the main thread. There, they block the calling thread until the task completes; the pool's workers drain the task's domain concurrently, so completion makes progress
//! cites: 30.3, 30.13, 33.2
//! expect: run
//! output: body
//!   finally 8
//! notes: Harvested from the #9377 review (r43-rev-c80-9377, p10_finally_wait). Hand trace. `Main` is a non-async Main, so `Result` is a legal blocking read there. `Twice(4)` awaits a 1 ms delay, then returns 8. The try prints `body` and returns 0; the `finally` runs on the way out, blocks on `t.Result` until the task completes, and prints `finally 8`. Covers the `return` inside try/finally path of Main.
module Conf;

public class C
  public static async method Twice(u: int): Task<int>
    await Task.Delay(1);
    return u * 2;
  end Twice;
end C;

public class Program
  public static method Main(): int
    using var t := C.Twice(4);
    try
      Console.WriteLine("body");
      return 0;
    finally
      Console.WriteLine("finally " + t.Result.ToString());
    end;
  end Main;
end Program;
