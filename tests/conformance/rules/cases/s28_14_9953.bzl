//! case: s28_14_9953
//! doc: spec
//! section: 28.14
//! title: an owned-return override may not store its callback in a field of this
//! rule: So an instance method whose return is `owned` keeps the callback only by a forward that is both
//! cites: 28.14
//! expect: reject
//! diagnostic: scoped
module Conf;

public class Counter
  private _n: int := 0;
  public method Hit() _n := _n + 1; end Hit;
  public method HitI(t: int) _n := _n + 1; end HitI;
  public property N: int => _n;
end Counter;
public class Holder
  private scoped _h: (() -> ())?;
  public constructor() end constructor;
  public constructor(scoped h: () -> ()) _h := h; end constructor;
  public method Set(scoped h: () -> ()) _h := h; end Set;
  public method Fire() _h?(); end Fire;
end Holder;
public class Token
  public constructor() end constructor;
end Token;
public class B
  public virtual method M(scoped h: () -> ()): owned Token return new Token(); end M;
end B;
public class K: B
  private scoped _g: (() -> ())?;
  public override method M(scoped h: () -> ()): owned Token _g := h; return new Token(); end M;
end K;
public class Program
  public static method Main()
    Console.WriteLine("done");
  end Main;
end Program;
