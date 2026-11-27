//! case: s7_7_9783
//! doc: spec
//! section: 7.7
//! title: a ?? join with a call on the left is stored into a function-typed field in three spellings
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.7, 28.9
//! expect: run
//! stdout: 2006
//! notes: Harvested from the #9577 review (r43-rev-c160-9553, probe c10_field_store). Per iteration the
//!   Slot field is assigned GetN() ?? gl (NF, 4), GetNull() ?? Mk() (Mk, 4) and GetNull() ?? gl
//!   (gl, 2) and called after each store: 10. 200 * 10 = 2000, plus F(1) + NF!(1) = 6, total 2006.
//!   Leak-only on base.
module Conf;

public class Holder
  public F: (int) -> int := lambda(x: int) => x * 2;
  public NF: ((int) -> int)? := lambda(x: int) => x * 4;
  public NN: ((int) -> int)? := null;

  public method GetN(): ((int) -> int)? => this.NF;

  public method GetNull(): ((int) -> int)? => this.NN;
end Holder;

public class Slot
  public F: ((int) -> int)? := null;
end Slot;

public class Program

  public static method Mk(): (int) -> int => lambda(x: int) => x + 3;

  public static method Main()
    using var h := new Holder();
    var gl: (int) -> int := lambda(x: int) => x + 1;
    var t := 0;
    for var i in 0 ..< 200 do
      using var s := new Slot();
      s.F := h.GetN() ?? gl;
      t := t + s.F!(1);
      s.F := h.GetNull() ?? Program.Mk();
      t := t + s.F!(1);
      s.F := h.GetNull() ?? gl;
      t := t + s.F!(1);
    end for;
    t := t + h.F(1) + h.NF!(1);
    Console.WriteLine(t);
  end Main;
end Program;
