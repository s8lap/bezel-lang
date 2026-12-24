//! case: s12_1_8617
//! doc: spec
//! section: 12.1
//! title: an override of a by-ref parameter at the same type is admitted
//! rule: limited as §11.2 limits it, to a by-value parameter: a `ref`, `out` or
//!   `out owned` parameter's type matches the overridden member's exactly.
//! cites: 12.1, 11.2, 22.3
//! expect: run
//! output: mid
//! notes: rvm-11245 review — the accepting twin of s12_1_8612 and s12_1_8613
//!   at the same position: the by-ref parameter's type is unchanged, so the
//!   override matches the base member exactly and the call reaches its body.
module M;
public class VB
  public constructor()
  end constructor;
  public virtual method M(ref x: string): string => "base";
end VB;
public class Mid: VB
  public constructor()
  end constructor;
  public override method M(ref x: string): string => "mid";
end Mid;
public class Program
  public static method Main(): int
    var v := "a";
    var g: VB := new Mid();
    Console.WriteLine(g.M(ref v));
    return 0;
  end Main;
end Program;
