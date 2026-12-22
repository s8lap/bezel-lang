//! case: s30_10_0017
//! doc: spec
//! section: 30.10
//! title: an owning WhenAll re-raises the first fault in input order, not the earliest
//! rule: Aggregation contracts: the aggregate settles only after every input has settled, and the first non-successful input is chosen in input order at that point
//! cites: 30.10
//! expect: run
//! stdout: A
//! issue: 7429
module Conf;

public class Program
  public static async method FailAsync(ms: int, tag: string): Task
    await Task.Delay(ms);
    throw new InvalidOperationException(tag);
  end FailAsync;

  public static async method Main(): Task
    var pending := new OwningArray<Task>();
    pending.Add(FailAsync(200, "A"));
    pending.Add(FailAsync(1, "B"));
    try
      await Task.WhenAll(move pending);
    catch
      var ex: InvalidOperationException => Console.WriteLine(ex.Message)
    end try;
  end Main;
end Program;
