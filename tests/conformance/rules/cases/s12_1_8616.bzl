//! case: s12_1_8616
//! doc: spec
//! section: 12.1
//! title: an override may not widen a parameter to another type parameter's nullable form
//! rule: Visibility, return type, parameter types, and parameter modifiers must
//!   match the base member exactly, with one allowance: an override may declare
//!   a parameter as `T?` where the overridden member declares `T`.
//! cites: 12.1, 14.1
//! expect: reject
//! diagnostic: parameter
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p42_other_typeparam.bezel.
//!   The base's parameter is the class's `T`; the override's is the class's
//!   other parameter `U`, so the allowance — which speaks of the overridden
//!   member's own `T` — does not reach it.
module M;
public class VB<T>
  public constructor()
  end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class Mid<T, U>: VB<T>
  public constructor()
  end constructor;
  public override method M(x: U?): string => "mid";
end Mid;
public class Program
  public static method Main(): int
    var g: VB<int> := new Mid<int, string>();
    Console.WriteLine(g.M(7));
    return 0;
  end Main;
end Program;
