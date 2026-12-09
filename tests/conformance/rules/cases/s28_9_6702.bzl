//! case: s28_9_6702
//! doc: spec
//! section: 28.9
//! title: function values returned by a generic virtual override and bound
//!   to locals are invoked later
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 22.2
//! expect: run
//! output: 1500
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
    var total: int := 0;
    for var i in 0..<200 do
      var f := s.GetG<int>(1, i mod 2 = 0);
      var g := s.GetG<string>("z", i mod 2 = 1);
      total := total + f(1) + g(2);
    end;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end P;
