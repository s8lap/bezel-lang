//! case: l6_5_0024
//! doc: stdlib
//! section: 6.5
//! title: RaiseAsync skips a handler whose Subscription ended while an earlier handler was suspended
//! rule: This holds at each turn of a `RaiseAsync`, between whose turns other code of the domain runs
//! cites: 6.5
//! expect: run
//! stdout: A1
//!   done
//! issue: 10872
module Conf;

public class Slot
  private owned _sub: Subscription?;
  public method Keep(owned s: Subscription)
    _sub := s;
  end Keep;
  public method End()
    _sub?.Dispose();
  end End;
end Slot;

public class Program
  public static async method Main(): Task
    using var ev := new AsyncEventSource<int>();
    using var slot := new Slot();
    using var first := ev.Subscribe(async lambda(v: int) => do
      await Task.Delay(20);
      Console.WriteLine($"A{v}");
    end);
    slot.Keep(ev.Subscribe(async lambda(v: int) => do
      await Task.Delay(1);
      Console.WriteLine($"B{v}");
    end));
    using var pass := ev.RaiseAsync(1);
    slot.End();
    await pass;
    Console.WriteLine("done");
  end Main;
end Program;
