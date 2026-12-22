//! case: s30_10_0019
//! doc: spec
//! section: 30.10
//! title: an OwningArray passed to WhenAll without move is rejected
//! rule: the owning overloads for tasks with no result and for value results, spelled `await Task.WhenAll(move tasks)`
//! cites: 22.6, 30.10
//! expect: reject
//! diagnostic: move
//! issue: 7429
module Conf;

public class Program
  public static async method DoubleAsync(ms: int): Task<int>
    await Task.Delay(ms);
    return ms * 2;
  end DoubleAsync;

  public static async method Main(): Task
    var pending := new OwningArray<Task<int>>();
    pending.Add(DoubleAsync(10));
    using var all := Task.WhenAll(pending);
    var results := await all;
    Console.WriteLine(results.Count);
  end Main;
end Program;
