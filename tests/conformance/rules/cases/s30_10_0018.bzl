//! case: s30_10_0018
//! doc: spec
//! section: 30.10
//! title: a cancelled input of an owning WhenAll counts as OperationCanceledException
//! rule: a cancelled input counting as `OperationCanceledException`
//! cites: 30.10
//! expect: run
//! stdout: cancelled
//! issue: 7429
module Conf;

public class Program
  public static async method FailAsync(ms: int, tag: string): Task
    await Task.Delay(ms);
    throw new InvalidOperationException(tag);
  end FailAsync;

  public static async method Main(): Task
    var pending := new OwningArray<Task>();
    pending.Add(Task.FromCancelled());
    pending.Add(FailAsync(1, "second"));
    try
      await Task.WhenAll(move pending);
    catch
      OperationCanceledException => Console.WriteLine("cancelled"),
      var ex: InvalidOperationException => Console.WriteLine(ex.Message)
    end try;
  end Main;
end Program;
