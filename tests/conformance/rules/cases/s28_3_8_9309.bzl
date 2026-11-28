//! case: s28_3_8_9309
//! doc: spec
//! section: 28.3.8
//! title: the twin of the #9859 repro: the lambda-assigned borrow is read with a plain borrow, not moved
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe r03_9859_repro (twin: move
//!   replaced by a plain borrow read)). Identical to s28_3_8_9311 except that `using var y := move b;` is
//!   `var y := b;`, a plain borrow of a borrow. b holds a borrow of o (Pt(3)), so y.v = 3: 200 x 3 = 600.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Holder
  public owned cur: Pt?;
  public constructor() this.cur := null; end constructor;
end Holder;

public class Program
  public static method Main(): int
    var sum := 0;
    var i := 0;
    while i < 200 do
      using var o := new Pt(3);
      var b: Pt? := null;
      var f := lambda() => do b := o; end;
      f();
      var y := b;
      sum += y!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
