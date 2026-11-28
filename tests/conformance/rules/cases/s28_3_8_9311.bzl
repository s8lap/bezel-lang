//! case: s28_3_8_9311
//! doc: spec
//! section: 28.3.8
//! title: a move of a captured local that a lambda assigned a borrow is rejected
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7, 28.3.3
//! expect: reject
//! diagnostic: `move` is not admitted on a borrow
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe r03_9859_repro). The lambda f
//!   assigns the borrow o to the captured local b. Source sets are the union over every assignment in any
//!   body, so b carries the borrow of o wherever it is read, including at the move: `move b` has nothing
//!   to transfer. The twin s28_3_8_9309 reads b with a plain borrow and compiles. Output is not run.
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
      using var y := move b;
      sum += y!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
