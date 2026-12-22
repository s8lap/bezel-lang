//! case: l6_5_0022
//! doc: stdlib
//! section: 6.5
//! title: a raise skips a handler whose Subscription an earlier handler disposed
//! rule: A subscription that has ended when its turn comes, because its `Subscription` was disposed, `Remove` took it off, or the source was disposed, is skipped
//! cites: 6.5
//! expect: run
//! stdout: A1
//!   A2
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
      slot.End();
    end);
    slot.Keep(ev.Subscribe(lambda(v: int) => Console.WriteLine($"B{v}")));
    ev.Raise(1);
    ev.Raise(2);
  end Main;
end Program;
