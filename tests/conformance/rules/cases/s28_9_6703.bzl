//! case: s28_9_6703
//! doc: spec
//! section: 28.9
//! title: a generic virtual arrow override over `??` returns a
//!   runtime-managed function value
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 22.2, 12.1
//! expect: run
//! output: 300
//! notes: Harvested from the rev-laneG-own review (harvest-now set).
module M;
class Holder
  public Fn: (int)->int;
  public constructor() this.Fn := lambda(x: int) => x + 7; end constructor;
  public static method Pick(some: bool): ((int)->int)?
    if some then return lambda(x: int) => x * 2; end;
    return null;
  end Pick;
  public virtual method GetG<T>(t: T, c: bool): (int)->int => this.Fn;
end Holder;
class Sub: Holder
  public constructor() base(); end constructor;
  public override method GetG<T>(t: T, c: bool): (int)->int => Holder.Pick(c) ?? lambda(x: int) => x + 3;
end Sub;
class P
  public static method Main(): int
    using var s: Holder := new Sub();
    var i: int := 0;
    var total: int := 0;
    while i < 100 do total := total + s.GetG<string>("a", i mod 2 = 0)(1); i := i + 1; end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end P;
