//! case: s28_9_6701
//! doc: spec
//! section: 28.9
//! title: a generic virtual arrow override returning a function value is
//!   invoked at three instantiations
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 22.2, 14.2
//! expect: run
//! output: 3598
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
    using var h: Holder := new Holder();
    using var s: Holder := new Sub();
    var total: int := 0;
    for var i in 0..<200 do
      var c := i mod 3 = 0;
      total := total + s.GetG<int>(1, c)(1) + s.GetG<string>("a", c)(1) + s.GetG<bool>(true, c)(1) + h.GetG<int>(2, c)(1);
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end P;
