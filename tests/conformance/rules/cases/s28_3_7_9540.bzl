//! case: s28_3_7_9540
//! doc: spec
//! section: 28.3.7
//! title: the borrow recipient of OwningDictionary.TryGetValue is narrowed by a null test and read
//! rule: Reading an owned local in a borrowing position leaves `x` unchanged
//! cites: 28.3.7, 28.3.4, 22.6, 7.4
//! expect: run
//! stdout: 3
//! issue: 9734
//! notes: Harvested from the #9734 review (probe a1_null_check_narrow; base-green). The recipient is read under a null test; the dictionary holds the key, so
//!   b is non-null and sum = 3.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main()
    var sum := 0;
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    var f := d.TryGetValue("k", out b);
    if b <> null then
      sum += b!.v;
    end;
    Console.WriteLine(sum);
  end Main;
end Program;
