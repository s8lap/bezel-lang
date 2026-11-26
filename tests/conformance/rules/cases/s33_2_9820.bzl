//! case: s33_2_9820
//! doc: spec
//! section: 33.2
//! title: an async Main returning Task of int awaits a task and completes
//! rule: For the `async` forms, the runtime drives `Main`'s task as the main domain's first continuation and blocks the **startup thread** — which runs outside any domain ([§30.13](#sec-runtime-model)) — until the task settles; the pool's workers drain the main domain meanwhile.
//! cites: 33.2, 30.13
//! expect: run
//! output: a=6
//! notes: Harvested from the #9377 review (r43-rev-c80-9377, p13_async_main_int). Hand trace. `public static async method Main(): Task<int>` is an accepted signature. `Twice(3)` awaits a 1 ms delay and returns 6; Main prints `a=6` and returns 6, the process exit status, which the corpus does not compare.
module Conf;

public class C
  public static async method Twice(u: int): Task<int>
    await Task.Delay(1);
    return u * 2;
  end Twice;
end C;

public class Program
  public static async method Main(): Task<int>
    var a := await C.Twice(3);
    Console.WriteLine("a=" + a.ToString());
    return a;
  end Main;
end Program;
