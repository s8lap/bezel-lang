//! case: s31_2_9717
//! doc: spec
//! section: 31.2
//! title: a generic class constructor's return from a nested if in its try still
//!   runs its finally
//! rule: `finally` runs whether the protected block completed normally, was exited
//!   by an exception (caught or uncaught), or was exited by `return`
//! cites: 31.2, 21.7, 14.1
//! expect: run
//! output: start
//!   ret
//!   fin
//!   v=2
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe E1/d6).
module Conf;
// trace: new G<string>("a", 2): v := 2; n > 0 and n mod 2 = 0, so ret and return; fin prints on the return edge; tail skipped; v=2.
public class G<T>
  public v: int;
  public constructor(x: T, n: int)
    v := n;
    try
      if n > 0 then
        if n mod 2 = 0 then
          Console.WriteLine("ret");
          return;
        end if;
      end if;
    finally
      Console.WriteLine("fin");
    end;
    Console.WriteLine("tail");
  end constructor;
end G;
public class Program
  public static method Main()
    Console.WriteLine("start");
    var g := new G<string>("a", 2);
    Console.WriteLine($"v={g.v}");
  end Main;
end Program;
