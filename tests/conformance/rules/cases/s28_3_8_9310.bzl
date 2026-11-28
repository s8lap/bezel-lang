//! case: s28_3_8_9310
//! doc: spec
//! section: 28.3.8
//! title: the accepting twin of the field-sourced reject: the lambda-assigned field borrow is read, not moved
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   r04_9859_lambda_assign_owned_field_read (twin: move replaced by a plain borrow read)). Identical to
//!   s28_3_8_9312 except that `using var y := move b;` is `var y := b;`. b holds a borrow of the Holder's
//!   field value Pt(4), so y.v = 4: 200 x 4 = 800.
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
      using var h := new Holder();
      h.cur := new Pt(4);
      var b: Pt? := null;
      var f := lambda() => do b := h.cur; end;
      f();
      var y := b;
      sum += y!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
