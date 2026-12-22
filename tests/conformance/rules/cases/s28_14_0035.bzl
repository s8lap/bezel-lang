//! case: s28_14_0035
//! doc: spec
//! section: 28.14
//! title: an owning aggregate over call-bounded tasks must itself be awaited
//! rule: the aggregate is itself bound by this rule — awaited to settlement before the callee returns, never stored, returned, dropped or passed to `Task.FireAndForget`
//! cites: 28.14, 30.10
//! expect: reject
//! diagnostic: settlement
//! issue: 7440
module Conf;

public class Program
  public static async method SayAsync(ms: int): Task
    await Task.Delay(ms);
    Console.WriteLine(ms);
  end SayAsync;

  public static async method FanOut(cb: (int) -> Task, xs: Array<int>): Task
    var pending := new OwningArray<Task>();
    for var x in xs do
      pending.Add(cb(x));
    end for;
    using var all := Task.WhenAll(move pending);
  end FanOut;

  public static async method Main(): Task
    var xs: Array<int> := [300, 100, 200];
    await FanOut(lambda(ms: int) => SayAsync(ms), xs);
    Console.WriteLine("done");
  end Main;
end Program;
