//! case: s31_2_9711
//! doc: spec
//! section: 31.2
//! title: a record constructor's return from a loop in its try still runs its
//!   finally
//! rule: `finally` runs whether the protected block completed normally, was exited
//!   by an exception (caught or uncaught), or was exited by `return`
//! cites: 31.2, 21.7
//! expect: run
//! output: start
//!   ret
//!   fin
//!   y=2
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe A2/F7).
module Conf;
// trace: new P(2): i runs 0, 1, 2; at i = 2 = x prints ret and returns out of the loop and the try; fin prints; tail is skipped; y=2.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      var i := 0;
      while i < 5 do
        if i = x then
          Console.WriteLine("ret");
          return;
        end if;
        i := i + 1;
      end;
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
