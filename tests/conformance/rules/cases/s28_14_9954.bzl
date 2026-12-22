//! case: s28_14_9954
//! doc: spec
//! section: 28.14
//! title: an owned-return method may not forward its callback to an owned child through ?.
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
public class K
  private owned _o: Holder? := null;
  public method M(scoped h: () -> ()): owned Token _o?.Set(h); return new Token(); end M;
end K;
public class Program
  public static method Main()
    Console.WriteLine("done");
  end Main;
end Program;
