//! case: s28_3_8_9307
//! doc: spec
//! section: 28.3.8
//! title: one lambda out-writing a captured local and another reading it agree on the borrowed value
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7
//! expect: run
//! stdout: 600
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   b06_two_lambdas_one_out_one_reads). f out-writes the dictionary element Pt(3) into b and g only
//!   reads b. After f() the read g() sees 3: 200 x 3 = 600.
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
      var g := lambda() => (if b = null then 0 else b!.v);
      var ok := f();
      sum += g();
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
