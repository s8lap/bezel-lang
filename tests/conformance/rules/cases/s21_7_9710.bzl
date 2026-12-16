//! case: s21_7_9710
//! doc: spec
//! section: 21.7
//! title: a bare return in a record constructor ends it with the assigned component
//!   and skips the rest
//! rule: Constructors and destructors use `return;` to exit early.
//! cites: 21.7
//! expect: run
//! output: start
//!   ret
//!   y=2
//!   tail
//!   y=3
//! issue: 8779
//! notes: Harvested from the r47 rev-m09 review (#8779, probe r1/r2 shape).
module Conf;
// trace: new P(2): Y := 2; even, so ret and return; tail skipped; y=2. new P(3): odd, so the return is not taken; tail prints; y=3.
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
    var p := new P(2);
    Console.WriteLine($"y={p.Y}");
    var q := new P(3);
    Console.WriteLine($"y={q.Y}");
  end Main;
end Program;
