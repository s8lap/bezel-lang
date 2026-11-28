//! case: s28_3_3_9300
//! doc: spec
//! section: 28.3.3
//! title: the twin of the nested-lambda reject: an inner lambda writing another local leaves b owned
//! rule: a **borrowed-state** LHS requires a borrow (or `null`) RHS
//! cites: 27.5, 28.3.8
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe a07 (twin: the inner lambda no
//!   longer assigns a borrow into b)). Identical to s28_3_3_9301 except that the inner lambda writes k :=
//!   o.v instead of b := o, so no assignment to b carries a borrow and the owned store b := new Pt(5) is
//!   legal. Each iteration reads b!.v = 5 and k = 3: 200 x 8 = 1600.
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
      var k := 0;
      var f := lambda() => do
        var g := lambda() => do k := o.v; end;
        g();
      end;
      b := new Pt(5);
      f();
      sum += b!.v + k;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
