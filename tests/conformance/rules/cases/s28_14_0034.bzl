//! case: s28_14_0034
//! doc: spec
//! section: 28.14
//! title: awaiting an owning collection's tasks one at a time does not discharge the call bound
//! rule: Awaiting an owning collection's tasks one at a time is not credited as such a discharge: the check does not count a loop's iterations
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
    for var t in pending.Drain() do
      using var u := move t;
      await u;
    end for;
  end FanOut;

  public static async method Main(): Task
    var xs: Array<int> := [300, 100, 200];
    await FanOut(lambda(ms: int) => SayAsync(ms), xs);
    Console.WriteLine("done");
  end Main;
end Program;
