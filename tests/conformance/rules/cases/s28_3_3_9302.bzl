//! case: s28_3_3_9302
//! doc: spec
//! section: 28.3.3
//! title: an owned store into a captured local a lambda wrote through out is rejected
//! rule: a **borrowed-state** LHS requires a borrow (or `null`) RHS
//! cites: 27.5, 28.3.8
//! expect: reject
//! diagnostic: is in the BORROWED state
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe r02_9865_no_move). f writes b
//!   through `out b` of TryGetValue (a borrow of the dictionary element), so b is in borrowed state
//!   wherever it is read; the owned store b := new Pt(5) is a fresh owned RHS for a borrowed-state LHS.
//!   The twin s28_3_8_9308 stores the owned value into a different local and compiles.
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
      using var d := new OwningDictionary<string, Pt>();
      d.Add("k", new Pt(3));
      var b: Pt? := null;
      var f := lambda() => d.TryGetValue("k", out b);
      b := new Pt(5);
      var ok := f();
      sum += b!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
