//! case: s7_7_9784
//! doc: spec
//! section: 7.7
//! title: a ?? join with a call on the left is added to an array of function values
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 28.9
//! expect: run
//! stdout: 2006
//! notes: Harvested from the #9577 review (r43-rev-c160-9553, probe c12_array_add). The three joins
//!   GetN() ?? gl (4), GetNull() ?? Mk() (4) and GetNull() ?? gl (2) are added to a fresh array
//!   each iteration and called through the array: 10 per iteration. 200 * 10 = 2000, plus F(1) +
//!   NF!(1) = 6, total 2006. Leak-only on base.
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
      using var a := new Array<(int) -> int>();
      a.Add(h.GetN() ?? gl);
      a.Add(h.GetNull() ?? Program.Mk());
      a.Add(h.GetNull() ?? gl);
      t := t + a[0](1) + a[1](1) + a[2](1);
    end for;
    t := t + h.F(1) + h.NF!(1);
    Console.WriteLine(t);
  end Main;
end Program;
