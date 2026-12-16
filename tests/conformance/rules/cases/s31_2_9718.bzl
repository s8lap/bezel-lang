//! case: s31_2_9718
//! doc: spec
//! section: 31.2
//! title: a break out of a loop inside a constructor's try completes the try;
//!   finally runs once, then tail
//! rule: `finally` runs whether the protected block completed normally, was exited
//!   by an exception (caught or uncaught), or was exited by `return`
//! cites: 31.2, 21.5
//! expect: run
//! output: start
//!   brk
//!   fin
//!   tail
//!   y=2
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe F5 (admitting twin of
//!   the return shapes)).
module Conf;
// trace: new P(2): the loop is inside the try; x mod 2 = 0 so prints brk and breaks out of the loop only; the try block completes normally, so fin prints once, then tail prints; the constructor ends normally; y=2.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      var i := 0;
      while i < 3 do
        if x mod 2 = 0 then
          Console.WriteLine("brk");
          break;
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
