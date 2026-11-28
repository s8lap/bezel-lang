//! case: s28_3_9_9717
//! doc: spec
//! section: 28.3.9
//! title: a generic choice instantiated over a borrow-holding record freezes src
//! rule: counts as a live local borrow of every held borrow's source
//! cites: 28.3.9, 3.6, 9.7, 35.4
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9764 review (r43-rev-c236-9764). Probe n12_choice_has_record. The value of
//!   record/choice type below holds a borrow of src, so `move src` while it is live is the
//!   consume-site freeze. Rejected on the base as well as the fix (a boundary of #9764's admission).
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

public record RD(D: Disp, Log: Disp);
public choice GC<T>
  Has(v: T),
  None;
end GC;

public class Program
  public static method Step(k: int): int
    var lg := new Disp(k);
    var src := new Disp(5);
    var rd := new RD(src, lg);
    var w0 := GC<RD>.Has(rd);
    var x := Sink.Take(move src);
    return x + (case w0 of Has(r) => r.D.N, None => 0) + lg.N;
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
