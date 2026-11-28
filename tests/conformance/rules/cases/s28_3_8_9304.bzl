//! case: s28_3_8_9304
//! doc: spec
//! section: 28.3.8
//! title: a lambda that assigns a borrow to a captured local makes it a borrow, and a plain read of it is fine
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   b03_lambda_assign_borrow_then_read). The lambda writes the borrow o into b, so b's set holds {o} and
//!   b is a borrow: reading b!.v is legal and sees o, Pt(3): 200 x 3 = 600.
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
      sum += b!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
