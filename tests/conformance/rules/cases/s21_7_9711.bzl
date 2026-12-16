//! case: s21_7_9711
//! doc: spec
//! section: 21.7
//! title: a constructor's return does not run the caller's finally before the
//!   caller's try ends
//! rule: `return` exits the nearest enclosing **callable** — method, constructor,
//!   destructor, lambda, property accessor, or indexer accessor.
//! cites: 21.7, 31.2
//! expect: run
//! output: start
//!   ret
//!   built
//!   y=2
//!   caller fin
//!   done
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe B1).
module Conf;
// trace: the return exits only the constructor (the nearest enclosing callable); control resumes in Main's try block, which prints built and y=2; the caller's finally runs when that try block ends, then done. The constructor's tail is skipped.
public record P
  public readonly property Y: int;
  public constructor(x: int)
    Y := x;
    if x mod 2 = 0 then
      Console.WriteLine("ret");
      return;
    end if;
    Console.WriteLine("tail");
  end constructor;
end P;
public class Program
  public static method Main()
    Console.WriteLine("start");
    try
      var p := new P(2);
      Console.WriteLine("built");
      Console.WriteLine($"y={p.Y}");
    finally
      Console.WriteLine("caller fin");
    end;
    Console.WriteLine("done");
  end Main;
end Program;
