//! case: s21_7_9712
//! doc: spec
//! section: 21.7
//! title: a this(...) constructor returning from its try runs its finally; the
//!   chaining one continues
//! rule: `return` exits the nearest enclosing **callable** — method, constructor,
//!   destructor, lambda, property accessor, or indexer accessor.
//! cites: 21.7, 31.2
//! expect: run
//! output: start
//!   ret
//!   fin
//!   chained
//!   y=2
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe E3).
module Conf;
// trace: new P() runs this(2): the chained constructor prints ret, returns (exiting only itself), its finally prints fin, its tail is skipped; the chaining constructor then continues and prints chained; y=2.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    try
      if x mod 2 = 0 then
        Console.WriteLine("ret");
        return;
      end if;
    finally
      Console.WriteLine("fin");
    end;
    Console.WriteLine("tail");
  end constructor;
  public constructor()
    this(2);
    Console.WriteLine("chained");
  end constructor;
end P;
public class Program
  public static method Main()
    Console.WriteLine("start");
    var p := new P();
    Console.WriteLine($"y={p.Y}");
  end Main;
end Program;
