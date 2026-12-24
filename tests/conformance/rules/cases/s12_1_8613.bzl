//! case: s12_1_8613
//! doc: spec
//! section: 12.1
//! title: an override may not widen an out parameter to a nullable type
//! rule: limited as §11.2 limits it, to a by-value parameter: a `ref`, `out` or
//!   `out owned` parameter's type matches the overridden member's exactly.
//! cites: 12.1, 11.2, 22.3
//! expect: reject
//! diagnostic: parameter
//! issue: 6731
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p41_out_widen.bezel.
//!   The `out` arm of the same limit: the parameter writes the caller's
//!   location, so its type may not change either. The compiler admits this one
//!   today (#6731) — it declines a by-ref widening only for a value type.
module M;
public class VB
  public constructor()
  end constructor;
  public virtual method M(out x: string): string
    x := "";
    return "base";
  end M;
end VB;
public class Mid: VB
  public constructor()
  end constructor;
  public override method M(out x: string?): string
    x := null;
    return "mid";
  end M;
end Mid;
public class Program
  public static method Main(): int
    var g: VB := new Mid();
    var v: string := "";
    Console.WriteLine(g.M(out v));
    return 0;
  end Main;
end Program;
