//! case: s28_3_9_9719
//! doc: spec
//! section: 28.3.9
//! title: a record holding a string and the value src.N does not freeze src
//! rule: a value-typed argument read from it, `Add(x.Id, move x)`, is no borrow and is unaffected
//! cites: 28.3.9, 3.6, 9.7
//! expect: run
//! stdout: 21900
//! notes: Harvested from the #9764 review (r43-rev-c236-9764). Probe a1_string_field_record. Per step: 5 +
//!   "hello".Length (5) + k = 10 + k, so 21900. Looped 200x; the sum over k = 0..199 is 19900 plus
//!   the per-step constant times 200. Red on the base (rejected at `move src`), green with the fix
//!   #9764.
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

public record SR(S: string, N: int);
public record BoxS(V: SR, Log: Disp);

public class Program
  public static method Step(k: int): int
    var lg := new Disp(k);
    var src := new Disp(5);
    var sr := new SR("hello", src.N);
    var w0 := new BoxS(sr, lg);
    var x := Sink.Take(move src);
    return x + w0.V.S.Length + w0.Log.N;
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
