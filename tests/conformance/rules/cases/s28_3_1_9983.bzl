//! case: s28_3_1_9983
//! doc: spec
//! section: 28.3.1
//! title: a consume inside an if-expression passed to a constructor is disposed once on each path
//! rule: the holder carries the disposal obligation: dispose exactly once, on every path
//! cites: 28.3.1, 28.3.3, 28.3
//! expect: run
//! output: 1
//!   0
//!   1
//!   0
//!   8
//! issue: 9716
//! notes: Harvested from the #9716 review (r43-rev-c187-9716, p33_new_arg). The temporary Pt that new
//!   builds for each .v read is destroyed at the end of its statement, so the four named Pt and the
//!   four temporaries make 8 destructor runs.
module Conf;

public class Pt
  public static Freed: int := 0;
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  destructor Pt.Freed := Pt.Freed + 1; end destructor;
end Pt;

public class Program
  public static method Cnt(xs: owned OwningArray<Pt>): int
    using var hold := move xs;
    return hold.Count;
  end Cnt;
  public static method Main()
    for var i in 0..<4 do
      var p := new Pt(i);
      var b := i mod 2 = 0;
      Console.WriteLine(new Pt((if b then Program.Cnt([p]) else 0)).v);
    end;
    Console.WriteLine(Pt.Freed);
  end Main;
end Program;
