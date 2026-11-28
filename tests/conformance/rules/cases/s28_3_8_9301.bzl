//! case: s28_3_8_9301
//! doc: spec
//! section: 28.3.8
//! title: a lambda that only reads a captured local does not make it a borrow; a later owned store is legal
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.3
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   a05_lambda_only_reads_b_then_owned_store). The lambda f only reads b (null test, then b!.v); the
//!   owned store b := new Pt(5) comes after f is formed. Reads add nothing to b's source set, so b is not
//!   a borrow and the store is legal. f() = 5: 1000.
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
      var b: Pt? := null;
      var f := lambda() => (if b = null then 0 else b!.v);
      b := new Pt(5);
      sum += f();
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
