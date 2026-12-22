//! case: s30_10_0014
//! doc: spec
//! section: 30.10
//! title: the owning WhenAll takes an OwningArray<Task>
//! rule: `Task.WhenAll(owned tasks: OwningArray<Task>): Task` — the same aggregation over tasks the aggregate owns from the call
//! cites: 30.10
//! expect: run
//! stdout: 100
//!   200
//!   300
//!   done
//! issue: 7429
module Conf;

public class Program
  public static async method SayAsync(ms: int): Task
    await Task.Delay(ms);
    Console.WriteLine(ms);
  end SayAsync;

  public static async method Main(): Task
    var pending := new OwningArray<Task>();
    pending.Add(SayAsync(300));
    pending.Add(SayAsync(100));
    pending.Add(SayAsync(200));
    await Task.WhenAll(move pending);
    Console.WriteLine("done");
  end Main;
end Program;
