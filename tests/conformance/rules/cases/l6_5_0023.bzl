//! case: l6_5_0023
//! doc: stdlib
//! section: 6.5
//! title: a handler subscribed during a raise is first invoked by the next raise
//! rule: A handler subscribed during the raise is first invoked by the next raise
//! cites: 6.5
//! expect: run
//! stdout: A1
//!   A2
//!   B2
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
  public static method Main()
    using var ev := new EventSource<int>();
    using var slot := new Slot();
    using var first := ev.Subscribe(lambda(v: int) => do
      Console.WriteLine($"A{v}");
      if v = 1 then
        slot.Keep(ev.Subscribe(lambda(w: int) => Console.WriteLine($"B{w}")));
      end if;
    end);
    ev.Raise(1);
    ev.Raise(2);
  end Main;
end Program;
