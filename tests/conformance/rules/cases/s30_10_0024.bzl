//! case: s30_10_0024
//! doc: spec
//! section: 30.10
//! title: a collection literal passed to WhenAll is ambiguous
//! rule: ranked by its elements, which grade alike at `Task.WhenAll(tasks: Array<Task>)` and at the owning no-result overload, so `Task.WhenAll([t1, t2])` is ambiguous
//! cites: 15.4, 22.6, 30.10
//! expect: reject
//! diagnostic: ambiguous
//! issue: 9432
module Conf;

public class Program
  public static async method SayAsync(ms: int): Task
    await Task.Delay(ms);
    Console.WriteLine(ms);
  end SayAsync;

  public static async method Main(): Task
    using var t1 := SayAsync(1);
    using var t2 := SayAsync(200);
    await Task.WhenAll([t1, t2]);
  end Main;
end Program;
