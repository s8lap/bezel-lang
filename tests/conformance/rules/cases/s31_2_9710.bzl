//! case: s31_2_9710
//! doc: spec
//! section: 31.2
//! title: a record constructor's return from a nested if in its try still runs its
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
//! notes: Harvested from the r47 rev-m09 review (#8779, probe A1).
module Conf;
// trace: new P(2): Y := 2; x > 0 and x mod 2 = 0, so prints ret and returns; the finally is entered on the return edge and prints fin; the statement after the try (tail) is skipped; the constructor ends and y=2 prints.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      if x > 0 then
        if x mod 2 = 0 then
          Console.WriteLine("ret");
          return;
        end if;
      end if;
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
