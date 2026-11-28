//! case: s28_3_8_9303
//! doc: spec
//! section: 28.3.8
//! title: a borrow stored into a captured local after a lambda forms is overwritten by the lambda out write
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   b02_borrow_store_after_lambda_then_read). b is a borrow-state local (every assignment to it is a
//!   borrow or an out location of a borrowed element): b := e stores a borrow of e, and f() then
//!   overwrites b through out with the dictionary element Pt(3). Reading b!.v after f() is 3 each
//!   iteration: 200 x 3 = 600.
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
      using var e := new Pt(9);
      var f := lambda() => d.TryGetValue("k", out b);
      b := e;
      var ok := f();
      sum += b!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
