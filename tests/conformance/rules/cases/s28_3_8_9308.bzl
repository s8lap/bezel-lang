//! case: s28_3_8_9308
//! doc: spec
//! section: 28.3.8
//! title: an owned store into a different local than the one a lambda out-wrote is legal and movable
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7, 28.3.3
//! expect: run
//! stdout: 1600
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   a03_owned_store_different_local_after_out_lambda). The lambda out-writes the dictionary element
//!   Pt(3) into b; the fresh Pt(5) goes to a different local c, which is moved into y. b is a borrow, c
//!   is owned: sum += 3 + 5 = 8 per iteration: 200 x 8 = 1600. This is the accepting twin of the
//!   s28_3_3_9302 reject, which stores the owned value into b itself.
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
      var c: Pt? := null;
      var f := lambda() => d.TryGetValue("k", out b);
      c := new Pt(5);
      var ok := f();
      using var y := move c;
      sum += b!.v + y!.v;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
