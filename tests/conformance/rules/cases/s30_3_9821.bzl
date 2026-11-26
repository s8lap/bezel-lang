//! case: s30_3_9821
//! doc: spec
//! section: 30.3
//! title: a startup-thread Result read in a void Main makes progress past an untaken early return
//! rule: `Wait()` and `Result` are synchronous escape hatches for **code running outside any domain** — in practice, the synchronous portion of program startup: a non-`async` `Main`, and code it calls directly on the main thread. There, they block the calling thread until the task completes; the pool's workers drain the task's domain concurrently, so completion makes progress
//! cites: 30.3, 30.13, 33.2
//! expect: run
//! output: r=8
//! notes: Harvested from the #9377 review (r43-rev-c80-9377, p12_void_main_no_return). Hand trace. `Twice(4)` returns 8, so the guard `t.Result > 100` is false, the early `return` is not taken, and the fall-through prints `r=8`. A void Main with a `return;` statement and an implicit end.
module Conf;

public class C
  public static async method Twice(u: int): Task<int>
    await Task.Delay(1);
    return u * 2;
  end Twice;
end C;

public class Program
  public static method Main()
    using var t := C.Twice(4);
    if t.Result > 100 then
      return;
    end;
    Console.WriteLine("r=" + t.Result.ToString());
  end Main;
end Program;
