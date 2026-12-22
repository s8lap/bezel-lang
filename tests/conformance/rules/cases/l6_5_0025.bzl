//! case: l6_5_0025
//! doc: stdlib
//! section: 6.5
//! title: a raise skips a handler that Remove took off during the raise
//! rule: A subscription that has ended when its turn comes, because its `Subscription` was disposed, `Remove` took it off, or the source was disposed, is skipped
//! cites: 6.5
//! expect: run
//! stdout: A1
//! issue: 10872
module Conf;

public class Program
  static method H(v: int)
    Console.WriteLine($"B{v}");
  end H;

  public static method Main()
    using var ev := new EventSource<int>();
    using var a := ev.Subscribe(lambda(v: int) => do
      Console.WriteLine($"A{v}");
      ev.Remove(H);
    end);
    ev.Add(H);
    ev.Raise(1);
  end Main;
end Program;
