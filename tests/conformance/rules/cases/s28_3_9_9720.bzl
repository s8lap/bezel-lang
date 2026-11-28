//! case: s28_3_9_9720
//! doc: spec
//! section: 28.3.9
//! title: a generic choice carrying the value src.N does not freeze src
//! rule: a value-typed argument read from it, `Add(x.Id, move x)`, is no borrow and is unaffected
//! cites: 28.3.9, 3.6, 9.7
//! expect: run
//! stdout: 21900
//! notes: Harvested from the #9764 review (r43-rev-c236-9764). Probe a5_gc_int. Per step: 5 + 5 + k, so
//!   21900. Looped 200x; the sum over k = 0..199 is 19900 plus the per-step constant times 200. Red
//!   on the base (rejected at `move src`), green with the fix #9764.
module Conf;

public class Disp
  public N: int;

  public constructor(n: int)
    N := n;
  end constructor;
end Disp;

public class Sink
  public static method Take(owned d: Disp): int
    var n := d.N;
    return n;
  end Take;
end Sink;

public choice GC<T>
  Has(v: T),
  None;
end GC;
public record Box<T>(V: T, Log: Disp);

public class Program
  public static method Step(k: int): int
    var lg := new Disp(k);
    var src := new Disp(5);
    var w0 := new Box<GC<int>>(GC<int>.Has(src.N), lg);
    var x := Sink.Take(move src);
    return x + (case w0.V of Has(v) => v, None => 0) + w0.Log.N;
  end Step;

  public static method Main(): int
    var t := 0;
    for var i in 0 ..< 200 do
      t := t + Program.Step(i);
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
