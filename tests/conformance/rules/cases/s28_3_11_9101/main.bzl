//! case: s28_3_11_9101
//! doc: spec
//! section: 28.3.11
//! title: a fresh imported-class source produced before a later argument throws is disposed during the unwind
//! rule: every already-produced, not-yet-consumed unbound owned temporary is disposed during unwinding
//!   by the same implicit `try`/`finally` mechanism as named locals
//! cites: 28.3.1, 28.2, 22.5
//! expect: run
//! output: 200
//!   200
//!   200
//! notes: Harvested from the #9852 review (r43-rev-c274-9852, probe D later-arg-throws). Two(new
//!   TSource(), Boom()) evaluates its arguments in textual order (22.5): the TSource is produced, then
//!   Boom throws before Two begins. The produced temporary was never transferred, so the unwind
//!   disposes it: made = freed = 200, caught = 200, and t stays 0 because Two never runs. This is the
//!   spec's own `Combine(new Connection("a"), Fail())` shape.
module Conf;
import Lib;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      try
        t := t + Runner.Two(new TSource(), Runner.Boom());
      catch
        InvalidOperationException => do Stats.caught := Stats.caught + 1; end
      end try;
    end for;
    Console.WriteLine(Stats.caught.ToString());
    Console.WriteLine(Stats.made.ToString());
    Console.WriteLine(Stats.freed.ToString());
    return 0;
  end Main;
end Program;
