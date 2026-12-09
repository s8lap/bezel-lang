//! case: s28_9_6705
//! doc: spec
//! section: 28.9
//! title: a generic arrow override whose `??` left operand is always
//!   non-null returns a function value
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 22.2, 12.1
//! expect: run
//! output: 200
//! notes: Harvested from the rev-laneG-own review (harvest-now set).
module M;
class Holder
  public static method Pick(some: bool): ((int)->int)?
    if some then return lambda(x: int) => x * 2; end;
    return null;
  end Pick;
  public virtual method GetG<T>(t: T, c: bool): (int)->int => lambda(x: int) => x;
end Holder;
class Sub: Holder
  public constructor() base(); end constructor;
  public override method GetG<T>(t: T, c: bool): (int)->int => Holder.Pick(true) ?? lambda(x: int) => x + 3;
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
