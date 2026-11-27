//! case: s7_7_9785
//! doc: spec
//! section: 7.7
//! title: the arms of an if expression may each be a ?? join with a call on the left
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 28.9
//! expect: run
//! stdout: 606
//! notes: Harvested from the #9577 review (r43-rev-c160-9553, probe c16_conditional_arm). For i < 100
//!   the join is GetNull() ?? Mk() (Mk(1) = 4); otherwise GetNull() ?? gl (gl(1) = 2). 100 * 4 +
//!   100 * 2 = 600, plus F(1) + NF!(1) = 6, total 606. Leak-only on base.
module Conf;

public class Holder
  public F: (int) -> int := lambda(x: int) => x * 2;
  public NF: ((int) -> int)? := lambda(x: int) => x * 4;
  public NN: ((int) -> int)? := null;

  public method GetN(): ((int) -> int)? => this.NF;

  public method GetNull(): ((int) -> int)? => this.NN;
end Holder;

public class Program

  public static method Mk(): (int) -> int => lambda(x: int) => x + 3;

  public static method Main()
    using var h := new Holder();
    var gl: (int) -> int := lambda(x: int) => x + 1;
    var t := 0;
    for var i in 0 ..< 200 do
      var r := (if i < 100 then h.GetNull() ?? Program.Mk() else h.GetNull() ?? gl);
      t := t + r(1);
    end for;
    t := t + h.F(1) + h.NF!(1);
    Console.WriteLine(t);
  end Main;
end Program;
