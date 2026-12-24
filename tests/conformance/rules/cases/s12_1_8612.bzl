//! case: s12_1_8612
//! doc: spec
//! section: 12.1
//! title: an override may not widen a ref parameter to a nullable type
//! rule: limited as §11.2 limits it, to a by-value parameter: a `ref`, `out` or
//!   `out owned` parameter's type matches the overridden member's exactly.
//! cites: 12.1, 11.2, 22.3
//! expect: reject
//! diagnostic: parameter
//! issue: 6731
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p40_ref_widen.bezel.
//!   A `ref` parameter aliases the caller's own storage, whose type the base's
//!   declaration fixed. The compiler admits this one today (#6731): its
//!   by-ref widening check declines only a VALUE type, on ABI grounds, and a
//!   reference type is admitted. The accepting twin of the same position is
//!   s12_1_8617 (the types equal).
module M;
public class VB
  public constructor()
  end constructor;
  public virtual method M(ref x: string): string => "base";
end VB;
public class Mid: VB
  public constructor()
  end constructor;
  public override method M(ref x: string?): string => "mid";
end Mid;
public class Program
  public static method Main(): int
    var v := "a";
    var g: VB := new Mid();
    Console.WriteLine(g.M(ref v));
    return 0;
  end Main;
end Program;
