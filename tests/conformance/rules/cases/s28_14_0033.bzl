//! case: s28_14_0033
//! doc: spec
//! section: 28.14
//! title: a loop fan-out over a call-bounded callback is discharged by the owning WhenAll
//! rule: A dynamically-sized fan-out holds the tasks in an owning collection and moves it into the owning overload ... awaiting that aggregate to settlement discharges every input the same way
//! cites: 28.14, 30.10
//! expect: run
//! stdout: 100
//!   200
//!   300
//!   done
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
    await Task.WhenAll(move pending);
  end FanOut;

  public static async method Main(): Task
    var xs: Array<int> := [300, 100, 200];
    await FanOut(lambda(ms: int) => SayAsync(ms), xs);
    Console.WriteLine("done");
  end Main;
end Program;
