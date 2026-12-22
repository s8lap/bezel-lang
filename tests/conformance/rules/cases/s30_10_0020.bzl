//! case: s30_10_0020
//! doc: spec
//! section: 30.10
//! title: a using var holder cannot be moved into the owning WhenAll
//! rule: A `using var` is owned but is additionally bound to its scope: it cannot be moved out of, only borrowed from
//! cites: 28.3, 30.10
//! expect: reject
//! diagnostic: using var
//! issue: 7429
module Conf;

public class Program
  public static async method SayAsync(ms: int): Task
    await Task.Delay(ms);
    Console.WriteLine(ms);
  end SayAsync;

  public static async method Main(): Task
    using var pending := new OwningArray<Task>();
    pending.Add(SayAsync(10));
    await Task.WhenAll(move pending);
  end Main;
end Program;
