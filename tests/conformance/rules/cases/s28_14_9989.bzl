//! case: s28_14_9989
//! doc: spec
//! section: 28.14
//! title: an async handler's late read through a disposed capture faults in checked mode
//! rule: The closure's storage lives until that frame settles, so a late read through a capture is checked disposal's to fault
//! cites: 28.14, 28.2, 30.1
//! expect: run
//! stdout: faulted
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
      await Task.Delay(40);
      try
        Console.WriteLine(u.N);
      catch e: DisposedAccessException =>
        Console.WriteLine("faulted");
      end;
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
