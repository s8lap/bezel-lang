//! case: s31_2_9719
//! doc: spec
//! section: 31.2
//! title: a record constructor whose try completes normally runs the finally and
//!   then the tail
//! rule: `finally` runs whether the protected block completed normally, was exited
//!   by an exception (caught or uncaught), or was exited by `return`
//! cites: 31.2
//! expect: run
//! output: start
//!   body
//!   fin
//!   tail
//!   y=3
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe D1/E5 (admitting
//!   control)).
module Conf;
// trace: new P(3): 3 mod 2 = 1 so the return is not taken; body prints, the try completes normally, fin prints, then tail; y=3.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      if x mod 2 = 0 then
        Console.WriteLine("ret");
        return;
      end if;
      Console.WriteLine("body");
    finally
      Console.WriteLine("fin");
    end;
    Console.WriteLine("tail");
  end constructor;
end P;

public class Program
  public static method Main()
    Console.WriteLine("start");
    var p := new P(3);
    Console.WriteLine($"y={p.Y}");
  end Main;
end Program;
