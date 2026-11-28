//! case: s28_3_8_9305
//! doc: spec
//! section: 28.3.8
//! title: a captured local reset to null in a loop and then written through out is read after each write
//! rule: its set is the union, over its initializer and every assignment to it in any body
//! cites: 27.5, 28.3.7
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9859 / #9865 review (r43-rev-c280-9859, probe
//!   c02_loop_null_store_then_lambda_out). Each outer iteration runs an inner loop twice: b := null (a
//!   null store adds no source), a lambda out-writes the dictionary element Pt(3) into b, and b!.v is
//!   read. 2 reads of 3 per outer iteration: 200 x 6 = 1200.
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
      var k := 0;
      while k < 2 do
        b := null;
        var f := lambda() => d.TryGetValue("k", out b);
        var ok := f();
        sum += b!.v;
        k += 1;
      end;
      i += 1;
    end;
    Console.WriteLine(sum.ToString());
    return 0;
  end Main;
end Program;
