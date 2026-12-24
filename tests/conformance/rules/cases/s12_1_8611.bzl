//! case: s12_1_8611
//! doc: spec
//! section: 12.1
//! title: an override may widen a value-typed parameter from int to int?
//! rule: an override may declare a parameter as `T?` where the overridden member
//!   declares `T` — the same contravariant nullability widening §11.2 grants
//!   interface implementations, admitted here for the same recorded reason (the
//!   override accepts more inputs than the virtual slot promises to pass; the
//!   reasoning applies verbatim), and limited as §11.2 limits it, to a
//!   by-value parameter
//! cites: 12.1, 11.2
//! expect: run
//! output: 7
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p11_concrete_value_widen.bezel.
//!   The corpus's own widening cases are over reference types; this one is the
//!   value-type arm of the same rule, and the caller's `int` reaches the
//!   override's body through the base's static type.
module M;
public class VB
  public constructor()
  end constructor;
  public virtual method M(x: int): int => x;
end VB;
public class Mid: VB
  public constructor()
  end constructor;
  public override method M(x: int?): int
    if x = null then return -1; end if;
    return x;
  end M;
end Mid;
public class Program
  public static method Main(): int
    var g: VB := new Mid();
    Console.WriteLine(g.M(7));
    return 0;
  end Main;
end Program;
