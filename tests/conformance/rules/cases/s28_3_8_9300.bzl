//! case: s28_3_8_9300
//! doc: spec
//! section: 28.3.8
//! title: a captured local that is only given an owned value and read by a lambda stays an owned local
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.3
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   a02_owned_store_before_lambda_read_only). b starts null, receives a fresh owned Pt(5) and is only
//!   read by the lambda: no assignment carries a borrow, so the source set of b holds no borrow and the
//!   owned store is the whole story. The lambda reads 5 each iteration: 200 x 5 = 1000.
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
      b := new Pt(5);
      var f := lambda() => b!.v;
      sum += f();
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
