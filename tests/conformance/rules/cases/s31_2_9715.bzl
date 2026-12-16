//! case: s31_2_9715
//! doc: spec
//! section: 31.2
//! title: a constructor's return runs the inner then the outer finally; the caller's
//!   runs at its try end
//! rule: `finally` runs whether the protected block completed normally, was exited
//!   by an exception (caught or uncaught), or was exited by `return`
//! cites: 31.2, 28.10, 21.7
//! expect: run
//! output: start
//!   ret
//!   inner fin
//!   outer fin
//!   y=2
//!   caller fin
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe C1).
module Conf;
// trace: new P(2): ret, then the return edge unwinds the establishment-ordered stack, innermost first: inner fin, outer fin; tail is skipped; the caller then prints y=2 and its own finally prints caller fin when its try block ends.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      try
        if x mod 2 = 0 then
          Console.WriteLine("ret");
          return;
        end if;
      finally
        Console.WriteLine("inner fin");
      end;
    finally
      Console.WriteLine("outer fin");
    end;
    Console.WriteLine("tail");
  end constructor;
end P;
public class Program
  public static method Main()
    Console.WriteLine("start");
    try
      var p := new P(2);
      Console.WriteLine($"y={p.Y}");
    finally
      Console.WriteLine("caller fin");
    end;
  end Main;
end Program;
