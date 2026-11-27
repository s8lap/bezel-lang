//! case: s7_7_9781
//! doc: spec
//! section: 7.7
//! title: a null-returning call on the left of ?? yields the borrowed local on the right
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 28.9
//! expect: run
//! stdout: 406
//! notes: Harvested from the #9577 review (r43-rev-c160-9553, probe c06 boundary). GetNull returns the
//!   null field NN, so the join is gl (x + 1). 200 * gl(1) = 400, plus F(1) + NF!(1) = 6, total
//!   406. This is the boundary twin of s7_7_9780 and s7_7_9782: the left arm is a call but yields
//!   null here.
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
      var r := h.GetNull() ?? gl;
      t := t + r(1);
    end for;
    t := t + h.F(1) + h.NF!(1);
    Console.WriteLine(t);
  end Main;
end Program;
