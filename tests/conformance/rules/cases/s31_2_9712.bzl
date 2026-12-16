//! case: s31_2_9712
//! doc: spec
//! section: 31.2
//! title: a record constructor's return from a catch arm still runs its finally
//! rule: `finally` runs whether the protected block completed normally, was exited
//!   by an exception (caught or uncaught), or was exited by `return`
//! cites: 31.2, 21.7
//! expect: run
//! output: start
//!   ret
//!   fin
//!   y=2
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe F4).
module Conf;
// trace: new P(2): the inner try throws, the catch arm prints ret and returns out of the constructor; the enclosing try's finally (the outer one) prints fin; tail is skipped; y=2.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      try
        throw new InvalidOperationException("boom");
      catch
        InvalidOperationException => do
          Console.WriteLine("ret");
          return;
        end,
      end try;
    finally
      Console.WriteLine("fin");
    end;
    Console.WriteLine("tail");
  end constructor;
end P;

public class Program
  public static method Main()
    Console.WriteLine("start");
    var p := new P(2);
    Console.WriteLine($"y={p.Y}");
  end Main;
end Program;
