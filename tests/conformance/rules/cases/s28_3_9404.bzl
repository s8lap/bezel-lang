//! case: s28_3_9404
//! doc: spec
//! section: 28.3
//! title: a lambda that declares its own `out var` target over a captured owned dictionary is admitted
//! rule: Mutation of captured **plain** (borrowed- or value-state) locals is unaffected
//! cites: 28.3, 27.5
//! expect: run
//! output: 3
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe t01). This is the accepting twin
//!   of s22_3_9420 and s22_3_9421: the `out` target `q` is the lambda's own local, and `d` is
//!   only read (a borrow). Green on staging (fix #9877).
module Conf;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var f := lambda() => do var ok := d.TryGetValue("k", out var q); Console.WriteLine(q!.v); end;
    f();
    return 0;
  end Main;
end Program;
