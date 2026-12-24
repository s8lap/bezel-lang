//! case: s12_1_8615
//! doc: spec
//! section: 12.1
//! title: an override must repeat the base's owned parameter modifier
//! rule: Parameter modifiers that must match: `ref`, `out`, `owned`, `scoped`
//!   … A mismatch — for example, a base method declaring `Foo(owned x: T)`
//!   and the override declaring `Foo(x: T)` — is a compile error
//! cites: 12.1, 11.2, 36.2
//! expect: reject
//! diagnostic: parameter modifiers
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p49_owned_modifier_mismatch.bezel,
//!   with the parameter's nullability left alone so that the modifier is the
//!   only difference.
module M;
public class VB<T>
  public constructor()
  end constructor;
  public virtual method M(owned x: T): string => "base";
end VB;
public class Mid<T>: VB<T>
  public constructor()
  end constructor;
  public override method M(x: T): string => "mid";
end Mid;
public class Program
  public static method Main(): int
    var g: VB<string> := new Mid<string>();
    Console.WriteLine(g.M("a"));
    return 0;
  end Main;
end Program;
