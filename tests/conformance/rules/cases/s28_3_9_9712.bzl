//! case: s28_3_9_9712
//! doc: spec
//! section: 28.3.9
//! title: a generic record instantiated over a class-typed borrow of src freezes src
//! rule: counts as a live local borrow of every held borrow's source
//! cites: 28.3.9, 3.6, 9.7, 35.4
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9764 review (r43-rev-c236-9764). Probe n3_gdisp (3.6's per-instantiation
//!   evaluation: G<Disp> holds a borrow). The value of record/choice type below holds a borrow of
//!   src, so `move src` while it is live is the consume-site freeze. Rejected on the base as well as
//!   the fix (a boundary of #9764's admission).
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

public record G<T>(V: T);
public record Box<T>(V: T, Log: Disp);

public class Program
  public static method Step(k: int): int
    var lg := new Disp(k);
    var src := new Disp(5);
    var v := new G<Disp>(src);
    var w0 := new Box<G<Disp>>(v, lg);
    var x := Sink.Take(move src);
    return x + w0.V.V.N + w0.Log.N;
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
