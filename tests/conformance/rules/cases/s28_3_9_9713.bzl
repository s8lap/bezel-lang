//! case: s28_3_9_9713
//! doc: spec
//! section: 28.3.9
//! title: a choice holding a borrow of src as a payload, wrapped in a record, freezes src
//! rule: counts as a live local borrow of every held borrow's source
//! cites: 28.3.9, 3.6, 9.7, 35.4
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9764 review (r43-rev-c236-9764). Probe n5_oc (35.4: a choice that holds
//!   borrows counts, whatever its classification). The value of record/choice type below holds a
//!   borrow of src, so `move src` while it is live is the consume-site freeze. Rejected on the base
//!   as well as the fix (a boundary of #9764's admission).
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

public choice OC
  One(d: Disp),
  Two(i: int);
end OC;
public record Box<T>(V: T, Log: Disp);

public class Program
  public static method Step(k: int): int
    var lg := new Disp(k);
    var src := new Disp(5);
    var v := OC.One(src);
    var w0 := new Box<OC>(v, lg);
    var x := Sink.Take(move src);
    return x + (case w0.V of One(d) => d.N, Two(i) => i) + w0.Log.N;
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
