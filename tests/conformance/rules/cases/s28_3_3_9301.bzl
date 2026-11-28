//! case: s28_3_3_9301
//! doc: spec
//! section: 28.3.3
//! title: an owned store into a captured local an inner lambda borrow-assigned is rejected
//! rule: a **borrowed-state** LHS requires a borrow (or `null`) RHS
//! cites: 27.5, 28.3.8
//! expect: reject
//! diagnostic: is in the BORROWED state
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   a07_nested_lambda_out_write_then_owned_store). The inner lambda g assigns the borrow o to b; the
//!   free bindings of g resolve in f and through f in Main, so b's set includes o. b is therefore in
//!   borrowed state at the store b := new Pt(5), and a borrowed-state left-hand side requires a borrow or
//!   null right-hand side. The twin s28_3_3_9300 has the inner lambda write another local and compiles.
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
      var f := lambda() => do
        var g := lambda() => do b := o; end;
        g();
      end;
      b := new Pt(5);
      f();
      sum += b!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
