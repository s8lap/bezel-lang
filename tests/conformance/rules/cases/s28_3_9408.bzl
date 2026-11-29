//! case: s28_3_9408
//! doc: spec
//! section: 28.3
//! title: a lambda that declares `out var` inside a nested lambda over a captured owned dictionary is admitted
//! rule: Mutation of captured **plain** (borrowed- or value-state) locals is unaffected
//! cites: 28.3, 27.5
//! expect: run
//! output: 3
//! notes: Harvested from the #9877 review (r43-rev-c288-9877, probe t06). The `out` target q is
//!   declared inside the inner lambda, and `d`, captured through two closures, is only read.
//!   Green on staging (fix #9877).
module Conf;
public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;
public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var f := lambda() => do
      var g := lambda() => do var ok := d.TryGetValue("k", out var q); Console.WriteLine(q!.v); end;
      g();
    end;
    f();
    return 0;
  end Main;
end Program;
