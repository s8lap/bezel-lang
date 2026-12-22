//! case: s28_14_9988
//! doc: spec
//! section: 28.14
//! title: an async handler that reads its capture before the first await may outlive the captured object
//! rule: its captures are under §30.1's source-outlives-settlement obligation, not under the bounding object's: a callback that may outlive them reads what it needs before its first `await`
//! cites: 28.14, 30.1
//! expect: run
//! stdout: resumed 7
//!   done
//! issue: 10873
module Conf;

public class U
  public N: int := 7;
end U;

public class Program
  static async method Sub(ev: AsyncEventSource<int>): Task
    using var u := new U();
    using var s := ev.Subscribe(async lambda(v: int) => do
      var n := u.N;
      await Task.Delay(40);
      Console.WriteLine($"resumed {n}");
    end);
    await Task.Delay(10);
  end Sub;

  public static async method Main(): Task
    using var ev := new AsyncEventSource<int>();
    using var t := Sub(ev);
    using var pass := ev.RaiseAsync(1);
    await t;
    await pass;
    Console.WriteLine("done");
  end Main;
end Program;
