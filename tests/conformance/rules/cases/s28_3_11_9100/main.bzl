//! case: s28_3_11_9100
//! doc: spec
//! section: 28.3.11
//! title: a fresh imported-class source at an imported IEnumerable formal is disposed when the callee throws
//! rule: Unbound owned temporaries are disposed at their full expression's end, after their uses, in
//!   reverse production order — on the normal edge as on the exception edge, where the pass runs during
//!   unwinding.
//! cites: 28.3.1, 28.2, 29.11
//! expect: run
//! output: 200
//!   200
//!   200
//! notes: Harvested from the #9852 review (r43-rev-c274-9852, probe B callee-throws). Late counts its
//!   IEnumerable<int> argument (4 elements) and then throws, so every one of the 200 calls is caught
//!   and t stays 0. Each new TSource() is an unbound owned temporary at a non-owned formal: it is
//!   disposed exactly once during unwinding, so made = freed = 200. Lines: caught, made, freed. The
//!   base failure is a use-after-free in the imported callee.
module Conf;
import Lib;

public class Program
  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      try
        t := t + Runner.Late(new TSource());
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
