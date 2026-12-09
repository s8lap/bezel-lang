//! case: s28_9_6706
//! doc: spec
//! section: 28.9
//! title: a generic virtual arrow getter returns a function-typed field and
//!   an override returns a lambda
//! rule: the type's lifetime is managed by the runtime without user
//!   involvement
//! cites: 28.9, 22.2
//! expect: run
//! output: 4000
//! notes: Harvested from the rev-laneG-own review (harvest-now set).
module M;
class Holder
  public Fn: (int)->int;
  public constructor() this.Fn := lambda(x: int) => x + 7; end constructor;
  public virtual method GetG<T>(t: T): (int)->int => this.Fn;
  public virtual method Call<T>(t: T, v: int): int => this.Fn(v);
end Holder;
class Sub: Holder
  public constructor() base(); end constructor;
  public override method GetG<T>(t: T): (int)->int => lambda(x: int) => x + 1;
  public override method Call<T>(t: T, v: int): int => this.GetG<T>(t)(v);
end Sub;
class P
  public static method Main(): int
    using var h: Holder := new Holder();
    using var s: Holder := new Sub();
    var total := 0;
    for var i in 0 ..< 200 do
      var f := h.GetG<int>(1);
      var g := s.GetG<int>(1);
      total := total + f(1) + g(1) + h.Call<string>("a", 1) + s.Call<string>("b", 1);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end P;
