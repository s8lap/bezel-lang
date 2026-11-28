//! case: s28_3_7_9100
//! doc: spec
//! section: 28.3.7
//! title: a lambda writing a captured local through a borrow out argument leaves a non-moving read legal
//! rule: borrowed- or value-state) locals is unaffected
//! cites: 27.5, 28.3.8
//! expect: run
//! output: True
//!   3
//! notes: Harvested from the #9795 review (r43-rev-c275-9795, probe v12 / corpus-candidates). The
//!   lambda stores into the captured plain local b through TryGetValue's out argument (stdlib 4: `out
//!   is borrow`). Mutation of a captured plain local is legal, and a read of b (`var z := b`) moves
//!   nothing, so the program is accepted. f() finds the key and returns True; z reads the dictionary's
//!   element 3. Admitting twin of s28_3_8_9100, which differs by the `move`.
module Conf;

public class Pt
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
end Pt;

public class Program
  public static method Main(): int
    using var d := new OwningDictionary<string, Pt>();
    d.Add("k", new Pt(3));
    var b: Pt? := null;
    var f := lambda() => d.TryGetValue("k", out b);
    var ok := f();
    var z := b;
    Console.WriteLine(ok.ToString());
    Console.WriteLine(z!.v.ToString());
    return 0;
  end Main;
end Program;
