//! case: s28_3_9409
//! doc: spec
//! section: 28.3
//! title: a lambda that passes `out` to its own parameter is admitted
//! rule: Mutation of captured **plain** (borrowed- or value-state) locals is unaffected
//! cites: 28.3, 27.5
//! expect: run
//! output: 3
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe t07). x is the lambda's own
//!   parameter, not a capture of an enclosing owned binding. Green on staging (fix #9877).
module Conf;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var f := lambda(x: Pt?) => do var ok := d.TryGetValue("k", out x); Console.WriteLine(x!.v); end;
    f(null);
    return 0;
  end Main;
end Program;
