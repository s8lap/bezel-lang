//! case: s7_7_9780
//! doc: spec
//! section: 7.7
//! title: a nullable-returning call on the left of ?? supplies the value when it is non-null
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 28.9
//! expect: run
//! stdout: 806
//! notes: Harvested from the #9577 review (r43-rev-c160-9553, probe c03). GetN returns NF (x * 4),
//!   non-null, so the join is NF and the borrowed right arm gl is not used. 200 * NF(1) = 800,
//!   plus F(1) + NF!(1) = 2 + 4 = 6, total 806. Leak-only on base.
module Conf;

public class Holder
  public F: (int) -> int := lambda(x: int) => x * 2;
  public NF: ((int) -> int)? := lambda(x: int) => x * 4;
  public NN: ((int) -> int)? := null;

  public method GetN(): ((int) -> int)? => this.NF;

  public method GetNull(): ((int) -> int)? => this.NN;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    var gl: (int) -> int := lambda(x: int) => x + 1;
    var t := 0;
    for var i in 0 ..< 200 do
      var r := h.GetN() ?? gl;
      t := t + r(1);
    end for;
    t := t + h.F(1) + h.NF!(1);
    Console.WriteLine(t);
  end Main;
end Program;
