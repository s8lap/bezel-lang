//! case: s12_1_8614
//! doc: spec
//! section: 12.1
//! title: an override may not widen its return type to a nullable type
//! rule: Return types must still match exactly (no covariance in this version).
//! cites: 12.1, 11.2
//! expect: reject
//! diagnostic: return type
//! notes: rvm-11245 review, r49-m51-11245 corpus-candidates/p44_return_widen.bezel.
//!   The allowance is a parameter's case alone: the base declares `M(x: T): T`
//!   and the override declares `M(x: T?): T?` — the parameter widening is
//!   admitted, the return's nullability change is not.
module M;
public class VB<T>
  public constructor()
  end constructor;
  public virtual method M(x: T): T => x;
end VB;
public class Mid<T>: VB<T>
  public constructor()
  end constructor;
  public override method M(x: T?): T? => x;
end Mid;
public class Program
  public static method Main(): int
    var g: VB<int> := new Mid<int>();
    Console.WriteLine(g.M(7).ToString());
    return 0;
  end Main;
end Program;
