//! case: s28_14_9956
//! doc: spec
//! section: 28.14
//! title: an owned-return method may invoke its scoped callback or capture it in a using var holder
//! rule: it may invoke it. It may not return it, move it into non-`scoped` storage
//! cites: 28.14
//! expect: run
//! output: 3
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
  public constructor() end constructor;
  public method M(scoped h: () -> ()): owned Token h(); return new Token(); end M;
  public method M2(scoped h: () -> ()): owned Token
    using var g := new Holder(lambda() => h());
    g.Fire();
    return new Token();
  end M2;
  public static method M3(scoped h: () -> ()): owned Token
    using var g := new Holder(lambda() => h());
    g.Fire();
    return new Token();
  end M3;
end K;
public class Program
  public static method Main()
    using var c := new Counter();
    using var k := new K();
    using var a := k.M(lambda() => c.Hit());
    using var b := k.M2(lambda() => c.Hit());
    using var d := K.M3(lambda() => c.Hit());
    Console.WriteLine(c.N);
  end Main;
end Program;
