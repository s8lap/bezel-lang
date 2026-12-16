//! case: s31_2_9713
//! doc: spec
//! section: 31.2
//! title: a using var inside a record constructor's try is disposed before its
//!   finally on a return
//! rule: an owned local or `using var` declared inside the protected block is
//!   disposed before the `finally` runs on every exit edge, and cleanups
//!   established before the `try` run after it
//! cites: 31.2, 28.10
//! expect: run
//! output: start
//!   ret
//!   dispose
//!   fin
//!   y=2
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe F2).
module Conf;
// trace: new P(2): the using var r is established inside the protected block, after the finally; prints ret and returns; on the return edge r is disposed first (dispose) and then the finally runs (fin); tail is skipped; y=2.
public class Res
  public constructor() end constructor;
  destructor
    Console.WriteLine("dispose");
  end destructor;
end Res;

public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      using var r := new Res();
      if x mod 2 = 0 then
        Console.WriteLine("ret");
        return;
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
